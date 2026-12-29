#ifndef NUMIDIUM_COMPONENTS_RENDER_UITEXTURE_HPP
#define NUMIDIUM_COMPONENTS_RENDER_UITEXTURE_HPP

#include "texture.hpp"

namespace Render
{
    // A file image or a presenter target. Keeping a batch alive also keeps its identity alive.
    struct UiTexture
    {
        UiTexture(unsigned width, unsigned height)
            : mWidth(width)
            , mHeight(height)
        {
        }
        explicit UiTexture(TexturePtr image)
            : mWidth(image->mWidth)
            , mHeight(image->mHeight)
            , mImage(std::move(image))
        {
        }
        virtual ~UiTexture() = default;
        const unsigned mWidth;
        const unsigned mHeight;
        const TexturePtr mImage;
    };

    using UiTexturePtr = std::shared_ptr<const UiTexture>;
}

#endif
