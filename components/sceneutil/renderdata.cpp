#include "renderdata.hpp"

#include "depth.hpp"
#include "material.hpp"

#include <components/debug/debuglog.hpp>

#include <osg/Geometry>
#include <osg/Image>

#include <cstring>
#include <stdexcept>
#include <type_traits>

namespace SceneUtil
{
    namespace
    {
        template <class Array, std::size_t N>
        osg::ref_ptr<Array> copyArray(Render::FloatStream<N> stream)
        {
            using Value = typename Array::value_type;
            static_assert(std::is_trivially_copyable_v<Value> && sizeof(Value) == N * sizeof(float));
            osg::ref_ptr<Array> result = new Array(static_cast<unsigned int>(stream.size()));
            if (!result->empty())
                std::memcpy(&result->front(), stream.mBytes.data(), result->size() * sizeof(Value));
            return result;
        }

        GLenum primitiveMode(Render::Topology topology)
        {
            switch (topology)
            {
                case Render::Topology::Triangles:
                    return osg::PrimitiveSet::TRIANGLES;
                case Render::Topology::TriangleStrip:
                    return osg::PrimitiveSet::TRIANGLE_STRIP;
                case Render::Topology::Lines:
                    return osg::PrimitiveSet::LINES;
            }
            throw std::logic_error("Unknown mesh topology");
        }
    }

    void applyMesh(osg::Geometry& target, const Render::MeshView& mesh, std::span<const unsigned int> uvSets)
    {
        for (const auto& [topology, indices] : mesh.mPrimitives)
            target.addPrimitiveSet(new osg::DrawElementsUShort(
                primitiveMode(topology), static_cast<unsigned int>(indices.size()), indices.data()));

        target.setVertexArray(copyArray<osg::Vec3Array>(mesh.mPositions));
        if (mesh.mNormals.size())
            target.setNormalArray(copyArray<osg::Vec3Array>(mesh.mNormals), osg::Array::BIND_PER_VERTEX);
        if (mesh.mColors.size())
            target.setColorArray(copyArray<osg::Vec4Array>(mesh.mColors), osg::Array::BIND_PER_VERTEX);

        if (mesh.mTexCoords.empty())
            return;
        for (unsigned int stage = 0; stage < uvSets.size(); ++stage)
        {
            const unsigned int set = uvSets[stage] < mesh.mTexCoords.size() ? uvSets[stage] : 0;
            target.setTexCoordArray(
                stage, copyArray<osg::Vec2Array>(mesh.mTexCoords[set]), osg::Array::BIND_PER_VERTEX);
        }
    }

    osg::Vec4f toOsg(const Render::Color& color)
    {
        return { color[0], color[1], color[2], color[3] };
    }

    void applyMaterial(Material& target, const Render::Material& material)
    {
        target.setDiffuse(toOsg(material.mDiffuse));
        target.setAmbient(toOsg(material.mAmbient));
        target.setEmission(toOsg(material.mEmissive));
        target.setEmissiveMultiplier(material.mEmissiveMultiplier);
        target.setSpecular(toOsg(material.mSpecular));
        target.setShininess(material.mShininess);
    }

    osg::ref_ptr<osg::Image> createImage(const Render::ImageView& source, std::string_view filename)
    {
        if (source.mLevels.empty())
            return nullptr;

        // Not fatal, but warn the user
        if (source.mFaces != 1)
            Log(Debug::Info) << "Unsupported multifaceted internal texture in " << filename;

        GLenum pixelformat = 0;
        // Pixel row alignment. Defining it to be consistent with OSG DDS plugin
        int packing = 1;
        switch (source.mFormat)
        {
            case Render::PixelFormat::RGB:
                pixelformat = GL_RGB;
                break;
            case Render::PixelFormat::RGBA:
                pixelformat = GL_RGBA;
                break;
            case Render::PixelFormat::Palette:
            case Render::PixelFormat::PaletteAlpha:
                pixelformat = GL_RED; // Each color is defined by a byte.
                break;
            case Render::PixelFormat::BGR:
                pixelformat = GL_BGR;
                break;
            case Render::PixelFormat::BGRA:
                pixelformat = GL_BGRA;
                break;
            case Render::PixelFormat::DXT1:
                pixelformat = GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
                packing = 2;
                break;
            case Render::PixelFormat::DXT3:
                pixelformat = GL_COMPRESSED_RGBA_S3TC_DXT3_EXT;
                packing = 4;
                break;
            case Render::PixelFormat::DXT5:
                pixelformat = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
                packing = 4;
                break;
            default:
                Log(Debug::Info) << "Unhandled internal pixel format " << static_cast<uint32_t>(source.mFormat)
                                 << " in " << filename;
                return nullptr;
        }

        int width = 0;
        int height = 0;

        std::vector<unsigned int> mipmapOffsets;
        for (unsigned int i = 0; i < source.mLevels.size(); ++i)
        {
            const auto& mip = source.mLevels[i];

            size_t mipSize = osg::Image::computeImageSizeInBytes(
                mip.mWidth, mip.mHeight, 1, pixelformat, GL_UNSIGNED_BYTE, packing);
            if (mip.mOffset > source.mPixels.size() || mipSize > source.mPixels.size() - mip.mOffset)
            {
                Log(Debug::Info) << "Internal texture's mipmap data out of bounds, ignoring texture";
                return nullptr;
            }

            if (i != 0)
                mipmapOffsets.push_back(mip.mOffset);
            else
            {
                width = mip.mWidth;
                height = mip.mHeight;
            }
        }

        if (width <= 0 || height <= 0)
        {
            Log(Debug::Info) << "Internal Texture Width and height must be non zero, ignoring texture";
            return nullptr;
        }

        osg::ref_ptr<osg::Image> image(new osg::Image);
        const auto pixels = source.mPixels;
        switch (source.mFormat)
        {
            case Render::PixelFormat::RGB:
            case Render::PixelFormat::RGBA:
            case Render::PixelFormat::BGR:
            case Render::PixelFormat::BGRA:
            case Render::PixelFormat::DXT1:
            case Render::PixelFormat::DXT3:
            case Render::PixelFormat::DXT5:
            {
                unsigned char* data = new unsigned char[pixels.size()];
                std::memcpy(data, pixels.data(), pixels.size());
                image->setImage(width, height, 1, pixelformat, pixelformat, GL_UNSIGNED_BYTE, data,
                    osg::Image::USE_NEW_DELETE, packing);
                break;
            }
            case Render::PixelFormat::Palette:
            case Render::PixelFormat::PaletteAlpha:
            {
                if (source.mPalette.size() != 256)
                {
                    Log(Debug::Info) << "Palettized texture in " << filename << " is invalid, ignoring";
                    return nullptr;
                }
                pixelformat = source.mFormat == Render::PixelFormat::PaletteAlpha ? GL_RGBA : GL_RGB;
                // We're going to convert the indices that pixel data contains
                // into real colors using the palette.
                const auto& palette = source.mPalette;
                const int numChannels = pixelformat == GL_RGBA ? 4 : 3;
                unsigned char* data = new unsigned char[pixels.size() * numChannels];
                unsigned char* pixel = data;
                for (unsigned char index : pixels)
                {
                    std::memcpy(pixel, &palette[index], sizeof(unsigned char) * numChannels);
                    pixel += numChannels;
                }
                for (unsigned int& offset : mipmapOffsets)
                    offset *= numChannels;
                image->setImage(width, height, 1, pixelformat, pixelformat, GL_UNSIGNED_BYTE, data,
                    osg::Image::USE_NEW_DELETE, packing);
                break;
            }
            default:
                return nullptr;
        }

        image->setMipmapLevels(mipmapOffsets);

        return image;
    }

    const char* textureName(Render::TextureRole role)
    {
        switch (role)
        {
            case Render::TextureRole::Diffuse:
                return "diffuseMap";
            case Render::TextureRole::Dark:
                return "darkMap";
            case Render::TextureRole::Detail:
                return "detailMap";
            case Render::TextureRole::Gloss:
                return "glossMap";
            case Render::TextureRole::Emissive:
                return "emissiveMap";
            case Render::TextureRole::Bump:
                return "bumpMap";
            case Render::TextureRole::Decal:
                return "decalMap";
        }
        throw std::logic_error("Unknown texture role");
    }

    osg::Matrix viewMatrix(const Render::CameraView& view)
    {
        const auto vector = [](const auto& v) { return osg::Vec3d(v[0], v[1], v[2]); };
        const auto eye = vector(view.mEye);
        return osg::Matrix::lookAt(eye, eye + vector(view.mForward), vector(view.mUp));
    }

    ProjectionMatrices projectionMatrices(const Render::Perspective& projection, bool reversedDepth)
    {
        const auto& [fov, nearClip, farClip, width, height, offset] = projection;
        const double aspect = projection.aspect();
        // OSG frustum culling always expects conventional depth, even when drawing with reversed Z.
        const osg::Matrix culling = osg::Matrix::perspective(fov, aspect, nearClip, farClip);
        ProjectionMatrices result{ culling,
            reversedDepth ? getReversedZProjectionMatrixAsPerspective(fov, aspect, nearClip, farClip) : culling };
        if (width != 0 && height != 0)
        {
            const auto translation = osg::Matrix::translate((offset[0] / width) * 2.0, (offset[1] / height) * 2.0, 0.0);
            result.mCulling.postMult(translation);
            result.mDrawing.postMult(translation);
        }
        return result;
    }
}
