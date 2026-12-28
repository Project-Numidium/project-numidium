#include "renderdata.hpp"

#include "data.hpp"
#include "node.hpp"
#include "property.hpp"
#include "texture.hpp"
#include <components/misc/strings/lower.hpp>
#include <components/render/actor.hpp>
#include <stdexcept>

#include <type_traits>

namespace Nif
{
    namespace
    {
        template <std::size_t N, class T>
        Render::FloatStream<N> stream(const std::vector<T>& values)
        {
            static_assert(std::is_trivially_copyable_v<T> && sizeof(T) == N * sizeof(float));
            return { std::as_bytes(std::span(values)) };
        }

        void addStrips(Render::MeshView& mesh, const std::vector<std::vector<unsigned short>>& strips)
        {
            for (const auto& strip : strips)
            {
                if (strip.size() >= 3)
                    mesh.mPrimitives.push_back({ Render::Topology::TriangleStrip, strip });
            }
        }

        Render::Color rgba(const osg::Vec3f& color, float alpha = 1.f)
        {
            return { color.x(), color.y(), color.z(), alpha };
        }
    }

    Render::Skin describeSkin(const NiSkinInstance& skin, size_t vertices)
    {
        if (skin.mData.empty() || skin.mData->mBones.size() < skin.mBones.size())
            throw std::runtime_error("Incomplete skin binding");
        const auto& data = skin.mData.get();
        Render::Skin result;
        result.mTransform = data.mTransform.toMatrix();
        if (!skin.mRoot.empty())
            result.mRootBone = skin.mRoot->mName;
        std::vector<Render::Skin::Weights> weights(vertices);
        for (size_t i = 0; i < skin.mBones.size(); ++i)
        {
            if (skin.mBones[i].empty())
                throw std::runtime_error("Missing bone in skin");
            const auto& source = data.mBones[i];
            result.mBones.push_back({ Misc::StringUtils::lowerCase(skin.mBones[i]->mName), source.mBoundSphere,
                source.mTransform.toMatrix() });
            for (const auto& [vertex, weight] : source.mWeights)
                weights.at(vertex).emplace_back(i, weight);
        }
        result.setInfluences(weights);
        return result;
    }

    Render::MeshView describeMesh(const NiGeometry& geometry)
    {
        if (geometry.mData.empty() || geometry.mData->mVertices.empty())
            return {};

        const NiGeometryData& data = geometry.mData.get();
        Render::MeshView mesh;
        const NiSkinPartition* skin = geometry.mSkin.empty() ? nullptr : geometry.mSkin->getPartitions();
        if (skin)
        {
            // Partition indices have already been remapped into the shared vertex stream.
            for (const auto& partition : skin->mPartitions)
            {
                if (!partition.mTrueTriangles.empty())
                    mesh.mPrimitives.push_back({ Render::Topology::Triangles, partition.mTrueTriangles });
                addStrips(mesh, partition.mTrueStrips);
            }
        }
        else if (geometry.mRecordType == RC_NiTriShape || geometry.mRecordType == RC_BSLODTriShape)
        {
            const auto& triangles = static_cast<const NiTriShapeData&>(data).mTriangles;
            if (triangles.empty())
                return {};
            mesh.mPrimitives.push_back({ Render::Topology::Triangles, triangles });
        }
        else if (geometry.mRecordType == RC_NiTriStrips)
        {
            addStrips(mesh, static_cast<const NiTriStripsData&>(data).mStrips);
            if (mesh.mPrimitives.empty())
                return {};
        }
        else if (geometry.mRecordType == RC_NiLines)
        {
            const auto& lines = static_cast<const NiLinesData&>(data).mLines;
            if (lines.empty())
                return {};
            mesh.mPrimitives.push_back({ Render::Topology::Lines, lines });
        }

        mesh.mPositions = stream<3>(data.mVertices);
        mesh.mNormals = stream<3>(data.mNormals);
        mesh.mTangents = stream<3>(data.mTangents);
        mesh.mBitangents = stream<3>(data.mBitangents);
        mesh.mColors = stream<4>(data.mColors);
        mesh.mTexCoords.reserve(data.mUVList.size());
        for (const auto& coords : data.mUVList)
            mesh.mTexCoords.push_back(stream<2>(coords));
        return mesh;
    }

    Render::Material describeMaterial(const NiMaterialProperty& property)
    {
        return { rgba(property.mDiffuse, property.mAlpha), rgba(property.mAmbient), rgba(property.mEmissive),
            rgba(property.mSpecular), property.mEmissiveMult, property.mGlossiness };
    }

    Render::TextureSource describeSource(const NiSourceTexture& texture)
    {
        if (texture.mExternal)
            return std::string_view(texture.mFile);
        if (texture.mData.empty())
            return {};

        const auto& data = texture.mData.get();
        Render::ImageView image;
        using Format = Render::PixelFormat;
        switch (data.mPixelFormat.mFormat)
        {
            case NiPixelFormat::Format::RGB:
                image.mFormat = Format::RGB;
                break;
            case NiPixelFormat::Format::RGBA:
                image.mFormat = Format::RGBA;
                break;
            case NiPixelFormat::Format::BGR:
                image.mFormat = Format::BGR;
                break;
            case NiPixelFormat::Format::BGRA:
                image.mFormat = Format::BGRA;
                break;
            case NiPixelFormat::Format::Palette:
                image.mFormat = Format::Palette;
                break;
            case NiPixelFormat::Format::PaletteAlpha:
                image.mFormat = Format::PaletteAlpha;
                break;
            case NiPixelFormat::Format::DXT1:
                image.mFormat = Format::DXT1;
                break;
            case NiPixelFormat::Format::DXT3:
                image.mFormat = Format::DXT3;
                break;
            case NiPixelFormat::Format::DXT5:
                image.mFormat = Format::DXT5;
                break;
            default:
                break;
        }
        image.mFaces = data.mNumFaces;
        image.mPixels = data.mData;
        if (data.mPixelFormat.mBitsPerPixel == 8 && !data.mPalette.empty())
            image.mPalette = data.mPalette->mColors;
        image.mLevels.reserve(data.mMipmaps.size());
        for (const auto& level : data.mMipmaps)
            image.mLevels.push_back({ level.mWidth, level.mHeight, level.mOffset });
        return image;
    }

    std::optional<Render::TextureView> describeTexture(const NiTexturingProperty& property, std::size_t stage)
    {
        using Role = Render::TextureRole;
        using Property = NiTexturingProperty;
        if (stage >= property.mTextures.size())
            return std::nullopt;

        const auto& texture = property.mTextures[stage];
        if (!texture.mEnabled)
        {
            // A flip controller can supply the entire base texture.
            if (stage == Property::BaseTexture && !property.mController.empty())
                return Render::TextureView{ Role::Diffuse, {}, 0, true, true };
            return std::nullopt;
        }

        Role role;
        switch (stage)
        {
            case Property::BaseTexture:
                role = Role::Diffuse;
                break;
            case Property::DarkTexture:
                role = Role::Dark;
                break;
            case Property::DetailTexture:
                role = Role::Detail;
                break;
            case Property::GlossTexture:
                role = Role::Gloss;
                break;
            case Property::GlowTexture:
                role = Role::Emissive;
                break;
            case Property::BumpTexture:
                role = Role::Bump;
                break;
            case Property::DecalTexture:
                role = Role::Decal;
                break;
            default:
                return std::nullopt;
        }

        Render::TextureView result{ role, {}, texture.mUVSet, texture.wrapS(), texture.wrapT() };
        if (!texture.mSourceTexture.empty())
            result.mSource = describeSource(texture.mSourceTexture.get());
        else if (property.mController.empty())
            return std::nullopt;
        return result;
    }
}
