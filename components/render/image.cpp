#include "image.hpp"

#include <png.h>
#include <turbojpeg.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace Render
{
    namespace
    {
        std::size_t byteCount(int width, int height)
        {
            if (width <= 0 || height <= 0 || width > 16384 || height > 16384)
                throw std::invalid_argument("Invalid capture dimensions");
            return static_cast<std::size_t>(width) * height * 4;
        }

        using Jpeg = std::unique_ptr<void, decltype(&tjDestroy)>;

        std::vector<char> encodeJpeg(const Image& source)
        {
            Jpeg encoder(tjInitCompress(), tjDestroy);
            if (!encoder)
                throw std::runtime_error("Cannot initialize JPEG encoder");

            unsigned char* buffer = nullptr;
            unsigned long size = 0;
            const int status = tjCompress2(encoder.get(), source.mPixels.data(), source.mWidth, 0, source.mHeight,
                TJPF_RGBA, &buffer, &size, TJSAMP_444, 95, 0);
            const std::unique_ptr<unsigned char, decltype(&tjFree)> output(buffer, tjFree);
            if (status != 0)
                throw std::runtime_error(tjGetErrorStr2(encoder.get()));
            return { buffer, buffer + size };
        }

        std::vector<char> encodePng(const Image& source)
        {
            png_image image{};
            image.version = PNG_IMAGE_VERSION;
            image.width = source.mWidth;
            image.height = source.mHeight;
            image.format = PNG_FORMAT_RGBA;
            png_alloc_size_t size = 0;
            if (!png_image_write_to_memory(&image, nullptr, &size, 0, source.mPixels.data(), 0, nullptr))
                throw std::runtime_error(image.message);
            std::vector<char> bytes(size);
            if (!png_image_write_to_memory(&image, bytes.data(), &size, 0, source.mPixels.data(), 0, nullptr))
                throw std::runtime_error(image.message);
            bytes.resize(size);
            return bytes;
        }

        std::vector<char> encodeTga(const Image& source)
        {
            // Uncompressed truecolor, upper-left origin, BGR triplets.
            std::vector<char> bytes(18, 0);
            bytes[2] = 2;
            bytes[12] = static_cast<char>(source.mWidth);
            bytes[13] = static_cast<char>(source.mWidth >> 8);
            bytes[14] = static_cast<char>(source.mHeight);
            bytes[15] = static_cast<char>(source.mHeight >> 8);
            bytes[16] = 24;
            bytes[17] = 0x20;
            bytes.reserve(18 + source.mPixels.size() / 4 * 3);
            for (std::size_t i = 0; i < source.mPixels.size(); i += 4)
                for (int channel : { 2, 1, 0 })
                    bytes.push_back(static_cast<char>(source.mPixels[i + channel]));
            return bytes;
        }
    }

    Image::Image(int width, int height)
        : mWidth(width)
        , mHeight(height)
        , mPixels(byteCount(width, height))
    {
    }

    std::vector<char> encodeImage(const Image& source, std::string_view format)
    {
        if (source.mPixels.size() != byteCount(source.mWidth, source.mHeight))
            throw std::invalid_argument("Invalid screenshot buffer");
        if (format == "jpg")
            return encodeJpeg(source);
        if (format == "png")
            return encodePng(source);
        if (format == "tga")
            return encodeTga(source);
        throw std::invalid_argument("Unsupported screenshot format");
    }

    Image decodeTrueColorTga(std::span<const char> data)
    {
        // Older saves used 32-bit TGA for fog. Support both raw and RLE truecolor rows.
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(data.data());
        if (data.size() < 18 || bytes[1] != 0 || (bytes[2] != 2 && bytes[2] != 10)
            || (bytes[16] != 24 && bytes[16] != 32) || (bytes[17] & 0xc0))
            throw std::runtime_error("Unsupported TGA header");
        const int width = bytes[12] | (bytes[13] << 8);
        const int height = bytes[14] | (bytes[15] << 8);
        const int channels = bytes[16] / 8;
        const bool rle = bytes[2] == 10;
        const bool right = (bytes[17] & 0x10) != 0;
        const bool top = (bytes[17] & 0x20) != 0;
        std::size_t offset = 18 + bytes[0];
        const auto count = byteCount(width, height) / 4;
        if (offset > data.size() || count > (data.size() - offset) / channels * (rle ? 128 : 1))
            throw std::runtime_error("Truncated TGA payload");
        Image result(width, height);
        for (std::size_t i = 0; i < count;)
        {
            if (offset >= data.size())
                throw std::runtime_error("Truncated TGA packet");
            const unsigned header = rle ? bytes[offset++] : 0;
            const unsigned run = (header & 127) + 1;
            const bool repeated = (header & 128) != 0;
            const unsigned length = (repeated ? 1 : run) * channels;
            if (run > count - i || length > data.size() - offset)
                throw std::runtime_error("Invalid TGA run");
            for (unsigned j = 0; j < run; ++j, ++i)
            {
                const auto* pixel = bytes + offset + (repeated ? 0 : j * channels);
                const auto x = right ? width - 1 - i % width : i % width;
                const auto y = top ? i / width : height - 1 - i / width;
                auto* dest = result.mPixels.data() + 4 * (y * width + x);
                dest[0] = pixel[2];
                dest[1] = pixel[1];
                dest[2] = pixel[0];
                dest[3] = channels == 4 ? pixel[3] : 255;
            }
            offset += length;
        }
        return result;
    }

    Image decodePng(std::span<const char> data)
    {
        png_image image{};
        image.version = PNG_IMAGE_VERSION;
        const std::unique_ptr<png_image, decltype(&png_image_free)> cleanup(&image, png_image_free);
        if (data.empty() || !png_image_begin_read_from_memory(&image, data.data(), data.size()))
            throw std::runtime_error("Invalid PNG header");
        Image result(static_cast<int>(image.width), static_cast<int>(image.height));
        image.format = PNG_FORMAT_RGBA;
        if (!png_image_finish_read(&image, nullptr, result.mPixels.data(), 0, nullptr))
            throw std::runtime_error(image.message);
        return result;
    }

    ImagePtr decodeJpeg(std::span<const char> data)
    {
        Jpeg decoder(tjInitDecompress(), tjDestroy);
        if (!decoder || data.empty() || data.size() > std::numeric_limits<unsigned long>::max())
            throw std::runtime_error("Cannot initialize JPEG decoder");
        const auto* bytes = reinterpret_cast<const unsigned char*>(data.data());
        const auto size = static_cast<unsigned long>(data.size());
        int w, h, sampling, colorSpace;
        if (tjDecompressHeader3(decoder.get(), bytes, size, &w, &h, &sampling, &colorSpace) != 0)
            throw std::runtime_error(tjGetErrorStr2(decoder.get()));
        auto image = std::make_shared<Image>(w, h);
        if (tjDecompress2(decoder.get(), bytes, size, image->mPixels.data(), w, 0, h, TJPF_RGBA, 0) != 0)
            throw std::runtime_error(tjGetErrorStr2(decoder.get()));
        return image;
    }

    Image cropAndScale(const Image& source, int width, int height)
    {
        if (source.mPixels.size() != byteCount(source.mWidth, source.mHeight))
            throw std::invalid_argument("Invalid source buffer");
        Image target(width, height);
        // Center the crop and sample at pixel centers to preserve the camera aspect ratio.
        const double scale = std::min(double(source.mWidth) / width, double(source.mHeight) / height);
        const auto coordinate = [scale](int pixel, int src, int dst) {
            return std::clamp((pixel + 0.5 - 0.5 * dst) * scale + 0.5 * (src - 1), 0.0, double(src - 1));
        };
        for (int y = 0; y < height; ++y)
        {
            const auto v = coordinate(y, source.mHeight, height);
            const int y0 = static_cast<int>(v);
            const int y1 = std::min(y0 + 1, source.mHeight - 1);
            for (int x = 0; x < width; ++x)
            {
                const auto u = coordinate(x, source.mWidth, width);
                const int x0 = static_cast<int>(u);
                const int x1 = std::min(x0 + 1, source.mWidth - 1);
                for (int channel = 0; channel < 4; ++channel)
                {
                    const auto sample = [&](int row) {
                        const auto* line = source.mPixels.data() + row * source.mWidth * 4 + channel;
                        return std::lerp(double(line[x0 * 4]), double(line[x1 * 4]), u - x0);
                    };
                    target.mPixels[(y * width + x) * 4 + channel]
                        = static_cast<std::uint8_t>(std::round(std::lerp(sample(y0), sample(y1), v - y0)));
                }
            }
        }
        return target;
    }
}
