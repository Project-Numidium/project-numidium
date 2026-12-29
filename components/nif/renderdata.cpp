#include "renderdata.hpp"
#include <components/misc/vector.hpp>

#include "data.hpp"
#include "extra.hpp"
#include "niffile.hpp"
#include "node.hpp"
#include "property.hpp"
#include "texture.hpp"

#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/render/actor.hpp>
#include <components/render/hierarchy.hpp>

#include <glm/common.hpp>

#include <cstring>
#include <stdexcept>
#include <type_traits>

namespace Nif
{
    Render::Hierarchy describeHierarchy(const NIFFile& file)
    {
        Render::Hierarchy result;
        std::vector<size_t> indices(file.mRecords.size(), Render::NoParent);
        const auto add = [&](const NiAVObject& object) {
            auto& index = indices.at(object.mRecordIndex);
            if (index == Render::NoParent)
            {
                index = result.mNodes.size();
                auto& node = result.mNodes.emplace_back();
                node.mId = std::uint64_t(object.mRecordIndex) + 1;
                node.mLocal = object.mTransform.matrix();
                if (object.isHidden() || object.mRecordType == RC_RootCollisionNode)
                    node.mMask = 0;
            }
            return index;
        };
        for (const auto* root : file.mRoots)
            if (const auto* object = dynamic_cast<const NiAVObject*>(root))
                result.mRoots.push_back(add(*object));
        for (size_t i = 0; i < result.mNodes.size(); ++i)
        {
            const auto& record = file.mRecords[result.mNodes[i].mId - 1];
            const auto* group = dynamic_cast<const NiNode*>(record.get());
            if (!group)
                continue;
            const auto* selection = dynamic_cast<const NiSwitchNode*>(group);
            for (size_t j = 0; j < group->mChildren.size(); ++j)
            {
                const auto& child = group->mChildren[j];
                if (child.empty())
                    continue;
                const auto index = add(*child.getPtr());
                result.mNodes[i].mChildren.push_back({ index, !selection || j == selection->mInitialIndex });
            }
        }
        return result;
    }

    std::shared_ptr<const Render::StaticModel> staticModel(const NIFFile& file)
    {
        for (const auto& record : file.mRecords)
        {
            const auto* object = dynamic_cast<const NiObjectNET*>(record.get());
            if (object && !object->mController.empty())
                return {};
            if (!dynamic_cast<const NiAVObject*>(object))
                continue;
            if (object->mRecordType != RC_NiNode && object->mRecordType != RC_RootCollisionNode
                && object->mRecordType != RC_NiTriShape && object->mRecordType != RC_NiTriStrips)
                return {};
            if (const auto* shape = dynamic_cast<const NiGeometry*>(object); shape && !shape->mSkin.empty())
                return {};
            // Markers and shadow-only shapes need the full material/visibility policy.
            for (const auto& extra : object->getExtraList())
                if (!extra.empty() && ((extra->mRecordType == RC_NiStringExtraData
                        && static_cast<const NiStringExtraData*>(extra.getPtr())->mData == "MRK")
                    || (extra->mRecordType == RC_BSXFlags
                        && (static_cast<const NiIntegerExtraData*>(extra.getPtr())->mData & 32))))
                    return {};
            if (Misc::StringUtils::ciStartsWith(object->mName, "shadow")
                || Misc::StringUtils::ciStartsWith(object->mName, "tri shadow"))
                return {};
        }

        auto model = std::make_shared<Render::StaticModel>();
        auto& scene = model->mScene;
        scene = describeHierarchy(file);
        model->mNames.reserve(scene.mNodes.size());
        for (const auto& node : scene.mNodes)
            model->mNames.push_back(static_cast<const NiAVObject&>(*file.mRecords[node.mId - 1]).mName);
        bool valid = false;
        scene.traverse([&](size_t index, Render::ScenePath, const glm::dmat4& world) {
            auto& node = scene.mNodes[index];
            const auto* shape = dynamic_cast<const NiGeometry*>(file.mRecords[node.mId - 1].get());
            if (!shape)
                return;
            if (!node.mMesh)
            {
                const auto view = describeMesh(*shape);
                auto indices = Render::triangleIndices(view);
                if (indices.empty())
                    return;
                auto mesh = std::make_shared<Render::Mesh>();
                mesh->mPositions.resize(view.mPositions.size());
                static_assert(sizeof(glm::vec3) == 3 * sizeof(float));
                std::memcpy(mesh->mPositions.data(), view.mPositions.mBytes.data(), view.mPositions.mBytes.size());
                mesh->mIndices.assign(indices.begin(), indices.end());
                node.mMesh = std::move(mesh);
            }
            for (const auto& point : node.mMesh->mPositions)
            {
                const glm::dvec3 p(world * glm::dvec4(point, 1.));
                model->mMin = valid ? glm::min(model->mMin, p) : p;
                model->mMax = valid ? glm::max(model->mMax, p) : p;
                valid = true;
            }
        });
        return valid ? model : nullptr;
    }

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

        Render::Color rgba(const Misc::Vec3f& color, float alpha = 1.f)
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
        result.mTransform = data.mTransform.matrix();
        if (!skin.mRoot.empty())
            result.mRootBone = skin.mRoot->mName;
        std::vector<Render::Skin::Weights> weights(vertices);
        for (size_t i = 0; i < skin.mBones.size(); ++i)
        {
            if (skin.mBones[i].empty())
                throw std::runtime_error("Missing bone in skin");
            const auto& source = data.mBones[i];
            result.mBones.push_back({ Misc::StringUtils::lowerCase(skin.mBones[i]->mName), source.mBoundSphere,
                source.mTransform.matrix() });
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
