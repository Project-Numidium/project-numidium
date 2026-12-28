#include "vsgtextures.hpp"

#include <components/misc/resourcehelpers.hpp>
#include <components/sceneutil/renderdata.hpp>
#include <components/vfs/manager.hpp>

#include <vsg/core/Array.h>
#include <vsg/core/Array2D.h>
#include <vsg/state/Sampler.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace MWRender
{
    namespace
    {
        using Image = vsg::ref_ptr<vsg::ImageInfo>;

        Image sample(vsg::ref_ptr<vsg::Data> pixels, bool wrapS, bool wrapT)
        {
            auto sampler = vsg::Sampler::create();
            sampler->addressModeU = wrapS ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sampler->addressModeV = wrapT ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sampler->maxLod = static_cast<float>(pixels->properties.mipLevels);
            return vsg::ImageInfo::create(sampler, pixels);
        }

        Image solid(unsigned char value)
        {
            auto pixels = vsg::ubvec4Array2D::create(1, 1, vsg::ubvec4(value, value, value, 255));
            pixels->properties.format = VK_FORMAT_R8G8B8A8_UNORM;
            return sample(pixels, true, true);
        }

    }

    // ImageManager is used solely as a CPU decoder. Copy the entire block chain
    // into VSG storage before the source cache and its VFS are released.
    vsg::ref_ptr<vsg::Data> copyVsgPixels(const osg::Image& source)
    {
        const auto width = static_cast<uint32_t>(source.s());
        const auto height = static_cast<uint32_t>(source.t());
        if (!source.data() || !width || !height || source.r() != 1)
            throw std::runtime_error("Invalid 2D texture");
        if (source.isCompressed())
        {
            vsg::Data::Properties properties;
            properties.blockWidth = properties.blockHeight = 4;
            properties.mipLevels = static_cast<uint8_t>(source.getNumMipmapLevels());
            switch (source.getPixelFormat())
            {
                case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
                    properties.format = VK_FORMAT_BC1_RGB_UNORM_BLOCK;
                    break;
                case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
                    properties.format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
                    break;
                case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
                    properties.format = VK_FORMAT_BC2_UNORM_BLOCK;
                    break;
                case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
                    properties.format = VK_FORMAT_BC3_UNORM_BLOCK;
                    break;
                default:
                    throw std::runtime_error("Unsupported compressed texture format");
            }
            // Array2D's dimension constructor allocates only level zero. Back its
            // view with storage for the complete DDS chain, including sub-block mips.
            auto storage = vsg::ubyteArray::create(source.getTotalSizeInBytesIncludingMipmaps());
            vsg::ref_ptr<vsg::Data> data;
            if (properties.format == VK_FORMAT_BC1_RGB_UNORM_BLOCK
                || properties.format == VK_FORMAT_BC1_RGBA_UNORM_BLOCK)
                data = vsg::block64Array2D::create(storage, 0, 8, (width + 3) / 4, (height + 3) / 4, properties);
            else
                data = vsg::block128Array2D::create(storage, 0, 16, (width + 3) / 4, (height + 3) / 4, properties);
            if (data->dataSize() > storage->dataSize())
                throw std::runtime_error("Truncated DDS mip chain");
            std::memcpy(data->dataPointer(), source.data(), data->dataSize());
            return data;
        }

        auto pixels = vsg::ubvec4Array2D::create(width, height);
        pixels->properties.format = VK_FORMAT_R8G8B8A8_UNORM;
        for (uint32_t y = 0; y < height; ++y)
            for (uint32_t x = 0; x < width; ++x)
            {
                const auto color = source.getColor(x, y);
                for (int k = 0; k < 4; ++k)
                    pixels->at(x, y)[k] = static_cast<uint8_t>(std::clamp(color[k], 0.f, 1.f) * 255.f + 0.5f);
            }
        return pixels;
    }

    VsgTextures::VsgTextures(const VFS::Manager& vfs)
        : mVfs(vfs)
        , mImages(&vfs, 0)
        , mWhite(solid(255))
        , mBlack(solid(0))
    {
    }

    VsgTextures::Image VsgTextures::load(const std::string& path, bool wrapS, bool wrapT)
    {
        const auto key = std::tuple{ path, wrapS, wrapT };
        {
            std::lock_guard lock(mMutex);
            if (auto it = mTextures.find(key); it != mTextures.end())
                return it->second;
        }
        // Decode outside the cache lock. Concurrent misses publish a single sampler.
        auto image = mImages.getImage(VFS::Path::Normalized(path));
        auto result = sample(copyVsgPixels(*image), wrapS, wrapT);
        std::lock_guard lock(mMutex);
        return mTextures.try_emplace(key, result).first->second;
    }

    void VsgTextures::prune()
    {
        std::erase_if(mTextures, [](const auto& item) { return item.second->referenceCount() == 1; });
    }

    VsgTextures::Image VsgTextures::texture(const Render::TextureView* view, bool glow)
    {
        if (view)
        {
            if (const auto* path = std::get_if<std::string_view>(&view->mSource); path && !path->empty())
            {
                const auto fixed = Misc::ResourceHelpers::correctTexturePath(VFS::Path::Normalized(*path), mVfs);
                return load(std::string(fixed.value()), view->mWrapS, view->mWrapT);
            }
            if (const auto* pixels = std::get_if<Render::ImageView>(&view->mSource))
                if (auto image = SceneUtil::createImage(*pixels, "embedded"))
                    return sample(copyVsgPixels(*image), view->mWrapS, view->mWrapT);
        }
        return glow ? mBlack : mWhite;
    }

    VsgTextures::Image VsgTextures::normal(const Render::TextureView* base, std::string_view suffix)
    {
        if (base && !suffix.empty())
        {
            if (const auto* path = std::get_if<std::string_view>(&base->mSource); path && !path->empty())
            {
                const auto fixed = Misc::ResourceHelpers::correctTexturePath(VFS::Path::Normalized(*path), mVfs);
                std::string name(fixed.value());
                if (auto dot = name.rfind('.'); dot != std::string::npos)
                {
                    name.insert(dot, suffix);
                    if (mVfs.exists(VFS::Path::Normalized(name)))
                        return load(name, base->mWrapS, base->mWrapT);
                }
            }
        }
        return {};
    }
}
