#ifndef NUMIDIUM_COMPONENTS_RENDER_IMAGE_HPP
#define NUMIDIUM_COMPONENTS_RENDER_IMAGE_HPP

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace Render
{
    // Tightly packed, top-to-bottom RGBA8. A completed readback can be shared
    // with the file writer or UI without retaining any renderer resources.
    struct Image
    {
        Image(int width, int height);

        int mWidth;
        int mHeight;
        std::vector<std::uint8_t> mPixels;
    };

    using ImagePtr = std::shared_ptr<const Image>;

    std::vector<char> encodeImage(const Image& source, std::string_view format);
    Image decodeTrueColorTga(std::span<const char> data);
    Image decodePng(std::span<const char> data);
    ImagePtr decodeJpeg(std::span<const char> data);
    Image cropAndScale(const Image& source, int width, int height);
}

#endif
