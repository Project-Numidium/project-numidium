#ifndef OPENMW_MWLUAV2_DATATYPES_IMAGERESOURCE_HPP
#define OPENMW_MWLUAV2_DATATYPES_IMAGERESOURCE_HPP

#include <memory>

#include <MyGUI_Types.h>

namespace MyGUI
{
    class ITexture;
}

namespace LuaV2
{
    inline constexpr char imageResourceType[] = "LuaV2.UI.ImageResource";

    struct ImageResource
    {
        std::shared_ptr<MyGUI::ITexture> mTexture;
        MyGUI::IntSize mSize;
        bool mFlipY = false;
    };
}

#endif
