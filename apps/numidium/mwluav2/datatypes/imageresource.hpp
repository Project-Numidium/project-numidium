#ifndef NUMIDIUM_MWLUAV2_DATATYPES_IMAGERESOURCE_HPP
#define NUMIDIUM_MWLUAV2_DATATYPES_IMAGERESOURCE_HPP

#include <memory>

#include <MyGUI_Types.h>

namespace MyGUI
{
    class ITexture;
}

namespace LuaV2
{
    inline constexpr char imageResourceType[] = "LuaV2.UI.ImageResource";

    // A live producer can replace its backing texture without invalidating ImageLabel.Source.
    struct LiveImage
    {
        virtual ~LiveImage() = default;
        virtual void tick(double dt) = 0;
        virtual void prepare() = 0;
        virtual void destroy() = 0;
        std::shared_ptr<MyGUI::ITexture> mTexture;
        MyGUI::IntSize mSize;
    };

    struct ImageResource
    {
        std::shared_ptr<MyGUI::ITexture> mTexture;
        MyGUI::IntSize mSize;
        bool mFlipY = false;
        std::shared_ptr<LiveImage> mLive;
        MyGUI::IntSize size() const { return mLive ? mLive->mSize : mSize; }
    };
}

#endif
