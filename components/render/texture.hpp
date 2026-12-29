#ifndef NUMIDIUM_COMPONENTS_RENDER_TEXTURE_HPP
#define NUMIDIUM_COMPONENTS_RENDER_TEXTURE_HPP

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Render
{
    enum class TextureFormat
    {
        RGBA8,
        BC1,
        BC1Alpha,
        BC2,
        BC3,
        BC4,
        BC5,
        BC7
    };

    // Levels are tightly packed, largest first. Offsets exclude the base level.
    struct Texture
    {
        std::string mName;
        TextureFormat mFormat = TextureFormat::RGBA8;
        unsigned mWidth = 0;
        unsigned mHeight = 0;
        unsigned mDepth = 1;
        bool mBottomLeft = false;
        std::vector<unsigned> mMipOffsets;
        std::vector<std::uint8_t> mPixels;
    };

    using TexturePtr = std::shared_ptr<const Texture>;
    using TextureFrames = std::shared_ptr<const std::vector<TexturePtr>>;
    // CPU sampling for small UI assets such as cursor images and palette strips.
    std::vector<std::uint8_t> unpackRgba(const Texture& texture);
    struct ImageView;
    TexturePtr embeddedTexture(const ImageView& source);
    Texture decodeTexture(std::span<const char> data, std::string_view extension, bool preserveOrigin = false);
}

#endif
