#include "vsgtextures.hpp"

#include <components/misc/resourcehelpers.hpp>
#include <components/nif/materialrules.hpp>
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

    vsg::ref_ptr<vsg::Data> copyVsgPixels(const Render::Texture& source)
    {
        using Format = Render::TextureFormat;
        if (source.mDepth != 1 || !source.mWidth || !source.mHeight)
            throw std::runtime_error("Expected a 2D texture");
        vsg::Data::Properties properties;
        properties.mipLevels = static_cast<uint8_t>(source.mMipOffsets.size() + 1);
        switch (source.mFormat)
        {
            case Format::RGBA8: properties.format = VK_FORMAT_R8G8B8A8_UNORM; break;
            case Format::BC1: properties.format = VK_FORMAT_BC1_RGB_UNORM_BLOCK; break;
            case Format::BC1Alpha: properties.format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK; break;
            case Format::BC2: properties.format = VK_FORMAT_BC2_UNORM_BLOCK; break;
            case Format::BC3: properties.format = VK_FORMAT_BC3_UNORM_BLOCK; break;
            case Format::BC4: properties.format = VK_FORMAT_BC4_UNORM_BLOCK; break;
            case Format::BC5: properties.format = VK_FORMAT_BC5_UNORM_BLOCK; break;
            case Format::BC7: properties.format = VK_FORMAT_BC7_UNORM_BLOCK; break;
        }
        auto storage = vsg::ubyteArray::create(source.mPixels.size());
        vsg::ref_ptr<vsg::Data> data;
        if (source.mFormat == Format::RGBA8)
            data = vsg::ubvec4Array2D::create(storage, 0, 4, source.mWidth, source.mHeight, properties);
        else
        {
            properties.blockWidth = properties.blockHeight = 4;
            const auto w = (source.mWidth + 3) / 4;
            const auto h = (source.mHeight + 3) / 4;
            if (source.mFormat == Format::BC1 || source.mFormat == Format::BC1Alpha || source.mFormat == Format::BC4)
                data = vsg::block64Array2D::create(storage, 0, 8, w, h, properties);
            else
                data = vsg::block128Array2D::create(storage, 0, 16, w, h, properties);
        }
        if (data->dataSize() > storage->dataSize())
            throw std::runtime_error("Truncated texture mip chain");
        std::memcpy(data->dataPointer(), source.mPixels.data(), source.mPixels.size());
        return data;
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
        std::lock_guard lock(mMutex);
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
                if (auto image = Render::embeddedTexture(*pixels))
                    return sample(copyVsgPixels(*image), view->mWrapS, view->mWrapT);
        }
        return glow ? mBlack : mWhite;
    }

    VsgTextures::Image VsgTextures::materialMap(std::string_view base, bool wrapS, bool wrapT)
    {
        if (const auto image = mImages.materialMap(base))
            return load(image->mName, wrapS, wrapT);
        return {};
    }

    VsgTextures::Image VsgTextures::normal(const Render::TextureView* base, std::string_view suffix, bool variants)
    {
        if (base && (variants || !suffix.empty()))
        {
            if (const auto* path = std::get_if<std::string_view>(&base->mSource); path && !path->empty())
            {
                const auto fixed = Misc::ResourceHelpers::correctTexturePath(VFS::Path::Normalized(*path), mVfs);
                if (variants)
                {
                    const auto map = Nif::variantNormal(fixed);
                    if (map != fixed && mVfs.exists(map))
                        return load(map.value(), base->mWrapS, base->mWrapT);
                    return {};
                }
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
