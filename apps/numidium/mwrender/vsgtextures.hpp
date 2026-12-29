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
    vsg::ref_ptr<vsg::Data> copyVsgPixels(const osg::Image& source);

    class VsgTextures
    {
        using Image = vsg::ref_ptr<vsg::ImageInfo>;
        const VFS::Manager& mVfs;
        Resource::ImageManager mImages;
        std::map<std::tuple<std::string, bool, bool>, Image> mTextures;
        std::mutex mMutex;
        Image mWhite;
        Image mBlack;

    public:
        Image load(const std::string& path, bool wrapS = true, bool wrapT = true);
        void prune();
        explicit VsgTextures(const VFS::Manager& vfs);
        Image texture(const Render::TextureView* view, bool glow);
        Image normal(const Render::TextureView* base, std::string_view suffix);
        size_t size() const { return mTextures.size(); }
    };
}

#endif
