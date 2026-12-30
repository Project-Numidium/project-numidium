#ifndef NUMIDIUM_MWRENDER_VSGTEXTURES_HPP
#define NUMIDIUM_MWRENDER_VSGTEXTURES_HPP

#include "vsgpixels.hpp"

#include <components/render/scene.hpp>
#include <components/resource/imagemanager.hpp>
#include <vsg/state/ImageInfo.h>

#include <map>
#include <mutex>
#include <tuple>

namespace MWRender
{

    class VsgTextures
    {
        using Image = vsg::ref_ptr<vsg::ImageInfo>;
        const VFS::Manager& mVfs;
        Resource::ImageManager mImages;
        std::map<std::tuple<std::string, bool, bool>, Image> mTextures;
        mutable std::mutex mMutex;
        Image mWhite;
        Image mBlack;

    public:
        Image load(const std::string& path, bool wrapS = true, bool wrapT = true);
        void prune();
        explicit VsgTextures(const VFS::Manager& vfs);
        Image texture(const Render::TextureView* view, bool glow);
        Image materialMap(std::string_view base, bool wrapS, bool wrapT);
        Image normal(const Render::TextureView* base, std::string_view suffix, bool variants);
        bool contains(const std::string& path) const
        {
            std::lock_guard lock(mMutex);
            return mTextures.contains({ path, true, true });
        }
        size_t size() const
        {
            std::lock_guard lock(mMutex);
            return mTextures.size();
        }
    };
}

#endif
