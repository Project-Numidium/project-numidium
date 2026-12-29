#include "texture.hpp"

#include "image.hpp"
#include "scene.hpp"

#include <SDL3/SDL_surface.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <stdexcept>

namespace Render
{
    namespace
    {
        using Bytes = std::span<const std::uint8_t>;
        using Format = TextureFormat;

        Bytes take(Bytes& bytes, std::size_t size)
        {
            if (size > bytes.size())
                throw std::runtime_error("Truncated texture");
            auto result = bytes.first(size);
            bytes = bytes.subspan(size);
            return result;
        }

        unsigned read(Bytes bytes, unsigned pos, unsigned count = 4)
        {
            unsigned value = 0;
            for (unsigned i = 0; i < count; ++i)
                value |= unsigned(bytes[pos + i]) << (8 * i);
            return value;
        }

        void dimensions(const Texture& image, unsigned levels)
        {
            if (!image.mWidth || !image.mHeight || !image.mDepth || image.mWidth > 16384 || image.mHeight > 16384
                || image.mDepth > 2048 || !levels
                || levels
                    > static_cast<unsigned>(std::bit_width(std::max({ image.mWidth, image.mHeight, image.mDepth }))))
                throw std::runtime_error("Invalid texture dimensions or mip count");
        }

        unsigned blockBytes(Format format)
        {
            return format == Format::BC1 || format == Format::BC1Alpha || format == Format::BC4 ? 8 : 16;
        }

        bool hasAlpha(Bytes blocks)
        {
            for (std::size_t i = 0; i < blocks.size(); i += 8)
            {
                const auto block = blocks.subspan(i, 8);
                if (read(block, 0, 2) <= read(block, 2, 2))
                {
                    const unsigned indices = read(block, 4);
                    if ((indices & (indices >> 1) & 0x55555555u) != 0)
                        return true;
                }
            }
            return false;
        }

        std::uint8_t channel(unsigned value, unsigned mask, unsigned fallback)
        {
            if (!mask)
                return static_cast<std::uint8_t>(fallback);
            const auto shift = std::countr_zero(mask);
            const auto range = mask >> shift;
            return static_cast<std::uint8_t>((std::uint64_t((value & mask) >> shift) * 255 + range / 2) / range);
        }

        Texture dds(Bytes bytes)
        {
            const auto header = take(bytes, 128);
            if (read(header, 0) != 0x20534444 || read(header, 4) != 124 || read(header, 76) != 32)
                throw std::runtime_error("Invalid DDS header");
            Texture result;
            result.mWidth = read(header, 16);
            result.mHeight = read(header, 12);
            result.mDepth = std::max(1u, read(header, 24));
            const auto levels = std::max(1u, read(header, 28));
            dimensions(result, levels);
            const auto flags = read(header, 80);
            unsigned bits = read(header, 88);
            std::array masks{ read(header, 92), read(header, 96), read(header, 100), read(header, 104) };
            if (flags & 4)
            {
                const std::string_view code(reinterpret_cast<const char*>(header.data() + 84), 4);
                if (code == "DXT1")
                    result.mFormat = flags & 1 ? Format::BC1Alpha : Format::BC1;
                else if (code == "DXT3" || code == "DXT2")
                    result.mFormat = Format::BC2;
                else if (code == "DXT5" || code == "DXT4")
                    result.mFormat = Format::BC3;
                else if (code == "ATI1" || code == "BC4U")
                    result.mFormat = Format::BC4;
                else if (code == "ATI2" || code == "BC5U")
                    result.mFormat = Format::BC5;
                else if (code == "DX10")
                {
                    const auto dx = take(bytes, 20);
                    const auto format = read(dx, 0);
                    if (format == 71 || format == 72)
                        result.mFormat = Format::BC1;
                    else if (format == 74 || format == 75)
                        result.mFormat = Format::BC2;
                    else if (format == 77 || format == 78)
                        result.mFormat = Format::BC3;
                    else if (format == 80)
                        result.mFormat = Format::BC4;
                    else if (format == 83)
                        result.mFormat = Format::BC5;
                    else if (format == 98 || format == 99)
                        result.mFormat = Format::BC7;
                    else if (format == 28 || format == 29 || format == 87 || format == 91)
                    {
                        bits = 32;
                        masks = { 255, 65280, 16711680, 4278190080u };
                        if (format >= 87)
                            std::swap(masks[0], masks[2]);
                    }
                    else
                        throw std::runtime_error("Unsupported DX10 texture format");
                }
                else
                    throw std::runtime_error("Unsupported DDS compression");
            }
            else if (flags & 0x20000)
                masks[1] = masks[2] = masks[0];
            else if (!(flags & (0x40 | 2)))
                throw std::runtime_error("Unsupported DDS pixel format");

            for (unsigned level = 0; level < levels; ++level)
            {
                if (level)
                    result.mMipOffsets.push_back(static_cast<unsigned>(result.mPixels.size()));
                const auto w = std::max(1u, result.mWidth >> level);
                const auto h = std::max(1u, result.mHeight >> level);
                const auto d = std::max(1u, result.mDepth >> level);
                if (result.mFormat != Format::RGBA8)
                {
                    const auto size = std::size_t((w + 3) / 4) * ((h + 3) / 4) * d * blockBytes(result.mFormat);
                    const auto data = take(bytes, size);
                    if (result.mFormat == Format::BC1 && hasAlpha(data))
                        result.mFormat = Format::BC1Alpha;
                    result.mPixels.insert(result.mPixels.end(), data.begin(), data.end());
                    continue;
                }
                if (bits == 0 || bits > 32 || bits % 8)
                    throw std::runtime_error("Unsupported DDS pixel depth");
                const auto stride = bits / 8;
                unsigned pitch = w * stride;
                if (level == 0 && (read(header, 8) & 8))
                    pitch = std::max(pitch, read(header, 20));
                const auto data = take(bytes, std::size_t(pitch) * h * d);
                const auto size = std::size_t(w) * h * d * 4;
                if (size > (1u << 30))
                    throw std::runtime_error("Oversized DDS texture");
                auto offset = result.mPixels.size();
                result.mPixels.resize(offset + size);
                for (unsigned row = 0; row < h * d; ++row)
                {
                    auto line = data.subspan(std::size_t(row) * pitch, pitch);
                    for (unsigned x = 0; x < w; ++x)
                    {
                        const auto value = read(line, stride * x, stride);
                        for (unsigned c = 0; c < 4; ++c)
                            result.mPixels[offset++] = channel(value, masks[c], c == 3 || (flags & 2) ? 255 : 0);
                    }
                }
            }
            return result;
        }

        Texture ktx(Bytes bytes, bool preserveOrigin)
        {
            const auto header = take(bytes, 64);
            if (std::memcmp(header.data(), "\xABKTX 11\xBB\r\n\x1A\n", 12) != 0 || read(header, 12) != 0x04030201
                || read(header, 48) != 0 || read(header, 52) != 1)
                throw std::runtime_error("Unsupported KTX layout");
            Texture result;
            result.mWidth = read(header, 36);
            result.mHeight = read(header, 40);
            result.mDepth = std::max(1u, read(header, 44));
            auto levels = std::max(1u, read(header, 56));
            dimensions(result, levels);
            const auto metadata = take(bytes, read(header, 60));
            const std::string_view keys(reinterpret_cast<const char*>(metadata.data()), metadata.size());
            result.mBottomLeft = keys.find("T=u") != std::string_view::npos;
            unsigned channels = 4;
            switch (read(header, 28))
            {
                case 0x83f0:
                    result.mFormat = Format::BC1;
                    break;
                case 0x83f1:
                    result.mFormat = Format::BC1Alpha;
                    break;
                case 0x83f2:
                    result.mFormat = Format::BC2;
                    break;
                case 0x83f3:
                    result.mFormat = Format::BC3;
                    break;
                case 0x8dbb:
                    result.mFormat = Format::BC4;
                    break;
                case 0x8dbd:
                    result.mFormat = Format::BC5;
                    break;
                case 0x8e8c:
                    result.mFormat = Format::BC7;
                    break;
                default:
                    if (read(header, 16) != 0x1401 || (read(header, 24) != 0x1908 && read(header, 24) != 0x1907))
                        throw std::runtime_error("Unsupported KTX format");
                    channels = read(header, 24) == 0x1907 ? 3 : 4;
            }
            for (unsigned level = 0; level < levels; ++level)
            {
                const auto size = read(take(bytes, 4), 0);
                auto data = take(bytes, size);
                take(bytes, (4 - size % 4) % 4);
                if (level)
                    result.mMipOffsets.push_back(static_cast<unsigned>(result.mPixels.size()));
                const auto w = std::max(1u, result.mWidth >> level);
                const auto h = std::max(1u, result.mHeight >> level);
                const auto d = std::max(1u, result.mDepth >> level);
                if (result.mFormat != Format::RGBA8)
                {
                    if (size != std::size_t((w + 3) / 4) * ((h + 3) / 4) * d * blockBytes(result.mFormat)
                        || (result.mBottomLeft && !preserveOrigin))
                        throw std::runtime_error("Invalid KTX block layout or orientation");
                    result.mPixels.insert(result.mPixels.end(), data.begin(), data.end());
                }
                else
                {
                    const unsigned pitch = (w * channels + 3) & ~3u;
                    if (size != std::size_t(pitch) * h * d)
                        throw std::runtime_error("Invalid KTX level size");
                    for (unsigned z = 0; z < d; ++z)
                        for (unsigned y = 0; y < h; ++y)
                        {
                            const auto row = result.mBottomLeft && !preserveOrigin ? h - 1 - y : y;
                            const auto line = data.subspan(std::size_t(z * h + row) * pitch, pitch);
                            for (unsigned x = 0; x < w; ++x)
                            {
                                const auto i = x * channels;
                                result.mPixels.insert(result.mPixels.end(),
                                    { line[i], line[i + 1], line[i + 2],
                                        channels == 4 ? line[i + 3] : std::uint8_t(255) });
                            }
                        }
                }
            }
            result.mBottomLeft &= preserveOrigin;
            return result;
        }

        Image bitmap(Bytes bytes)
        {
            using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
            Surface source(SDL_LoadBMP_IO(SDL_IOFromConstMem(bytes.data(), bytes.size()), true), SDL_DestroySurface);
            if (!source)
                throw std::runtime_error(SDL_GetError());
            Image result(source->w, source->h);
            if (!SDL_ConvertPixels(source->w, source->h, source->format, source->pixels, source->pitch,
                    SDL_PIXELFORMAT_RGBA32, result.mPixels.data(), result.mWidth * 4))
            {
                Surface converted(SDL_ConvertSurface(source.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
                if (!converted)
                    throw std::runtime_error(SDL_GetError());
                for (int y = 0; y < result.mHeight; ++y)
                    std::memcpy(result.mPixels.data() + y * result.mWidth * 4,
                        static_cast<const char*>(converted->pixels) + y * converted->pitch, result.mWidth * 4);
            }
            return result;
        }

        Image tga(Bytes bytes)
        {
            const auto header = take(bytes, 18);
            const unsigned kind = header[2] & 7;
            const bool rle = header[2] & 8;
            const auto depth = header[16];
            const auto paletteDepth = header[7];
            if ((header[17] & 0xc0) || header[2] > 11 || kind < 1 || kind > 3 || header[1] != (kind == 1)
                || (depth != 8 && depth != 15 && depth != 16 && depth != 24 && depth != 32)
                || (kind == 1 && (depth > 16 || paletteDepth < 15 || paletteDepth > 32)) || (kind == 2 && depth == 8)
                || (kind == 3 && depth > 16))
                throw std::runtime_error("Unsupported TGA header");
            take(bytes, header[0]);
            const unsigned first = read(header, 3, 2);
            const unsigned stride = (depth + 7) / 8;
            const unsigned paletteStride = (paletteDepth + 7) / 8;
            const auto palette = take(bytes, kind == 1 ? read(header, 5, 2) * paletteStride : 0);
            const auto width = read(header, 12, 2);
            const auto height = read(header, 14, 2);
            const auto count = std::size_t(width) * height;
            if (count > bytes.size() / stride * (rle ? 128 : 1))
                throw std::runtime_error("Truncated TGA");
            Image result(width, height);
            for (std::size_t i = 0; i < count;)
            {
                const unsigned packet = rle ? take(bytes, 1)[0] : 0;
                const auto run = (packet & 127) + 1;
                if (run > count - i)
                    throw std::runtime_error("Invalid TGA packet");
                Bytes pixel;
                for (unsigned j = 0; j < run; ++j, ++i)
                {
                    if (!j || !(packet & 128))
                    {
                        pixel = take(bytes, stride);
                        if (kind == 1)
                        {
                            const unsigned index = read(pixel, 0, stride) - first;
                            if (index >= palette.size() / paletteStride)
                                throw std::runtime_error("Invalid TGA palette index");
                            pixel = palette.subspan(index * paletteStride, paletteStride);
                        }
                    }
                    const auto x = (header[17] & 16) ? width - 1 - i % width : i % width;
                    const auto y = (header[17] & 32) ? i / width : height - 1 - i / width;
                    auto* dest = result.mPixels.data() + 4 * (y * width + x);
                    dest[3] = 255;
                    if (kind == 3)
                    {
                        dest[0] = dest[1] = dest[2] = pixel[0];
                        if (stride == 2)
                            dest[3] = pixel[1];
                    }
                    else if (pixel.size() == 2)
                    {
                        // 16-bit TGA alpha is ignored by Morrowind, including indexed images.
                        const auto value = read(pixel, 0, 2);
                        for (unsigned c = 0; c < 3; ++c)
                            dest[c] = channel(value, 31u << (10 - 5 * c), 0);
                    }
                    else
                    {
                        dest[0] = pixel[2];
                        dest[1] = pixel[1];
                        dest[2] = pixel[0];
                        if (pixel.size() == 4)
                            dest[3] = pixel[3];
                    }
                }
            }
            return result;
        }
    }

    Image decodeTrueColorTga(std::span<const char> data)
    {
        return tga(Bytes(reinterpret_cast<const std::uint8_t*>(data.data()), data.size()));
    }

    TexturePtr embeddedTexture(const ImageView& source)
    {
        if (source.mLevels.empty() || source.mFormat == PixelFormat::Unknown || source.mFaces == 0)
            return {};
        auto result = std::make_shared<Texture>();
        result->mWidth = source.mLevels.front().mWidth;
        result->mHeight = source.mLevels.front().mHeight;
        if (!result->mWidth || !result->mHeight || result->mWidth > 16384 || result->mHeight > 16384
            || source.mLevels.size() > 15)
            return {};
        const bool indexed = source.mFormat == PixelFormat::Palette || source.mFormat == PixelFormat::PaletteAlpha;
        if (indexed && source.mPalette.size() != 256)
            return {};
        switch (source.mFormat)
        {
            case PixelFormat::DXT1:
                result->mFormat = Format::BC1Alpha;
                break;
            case PixelFormat::DXT3:
                result->mFormat = Format::BC2;
                break;
            case PixelFormat::DXT5:
                result->mFormat = Format::BC3;
                break;
            default:
                break;
        }
        const bool reverse = source.mFormat == PixelFormat::BGR || source.mFormat == PixelFormat::BGRA;
        const bool alpha = source.mFormat == PixelFormat::RGBA || source.mFormat == PixelFormat::BGRA;
        const unsigned stride = indexed ? 1 : alpha ? 4 : 3;
        for (std::size_t i = 0; i < source.mLevels.size(); ++i)
        {
            const auto& mip = source.mLevels[i];
            if (mip.mWidth != std::max(1u, result->mWidth >> i) || mip.mHeight != std::max(1u, result->mHeight >> i))
                return {};
            const auto count = std::size_t(mip.mWidth) * mip.mHeight;
            const auto size = result->mFormat == Format::RGBA8
                ? count * stride
                : std::size_t((mip.mWidth + 3) / 4) * ((mip.mHeight + 3) / 4) * blockBytes(result->mFormat);
            if (mip.mOffset > source.mPixels.size() || size > source.mPixels.size() - mip.mOffset)
                return {};
            const auto bytes = source.mPixels.subspan(mip.mOffset, size);
            if (i)
                result->mMipOffsets.push_back(static_cast<unsigned>(result->mPixels.size()));
            if (result->mFormat != Format::RGBA8 || source.mFormat == PixelFormat::RGBA)
            {
                result->mPixels.insert(result->mPixels.end(), bytes.begin(), bytes.end());
                continue;
            }
            auto offset = result->mPixels.size();
            result->mPixels.resize(offset + 4 * count);
            for (std::size_t j = 0; j < bytes.size(); j += stride)
            {
                auto* pixel = result->mPixels.data() + offset;
                if (indexed)
                {
                    std::memcpy(pixel, &source.mPalette[bytes[j]], 4);
                    if (source.mFormat == PixelFormat::Palette)
                        pixel[3] = 255;
                }
                else
                {
                    pixel[0] = bytes[j + (reverse ? 2 : 0)];
                    pixel[1] = bytes[j + 1];
                    pixel[2] = bytes[j + (reverse ? 0 : 2)];
                    pixel[3] = alpha ? bytes[j + 3] : 255;
                }
                offset += 4;
            }
        }
        return result;
    }

    Texture decodeTexture(std::span<const char> data, std::string_view extension, bool preserveOrigin)
    {
        const Bytes bytes(reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
        if (extension == "dds")
            return dds(bytes);
        if (extension == "ktx")
            return ktx(bytes, preserveOrigin);
        auto decode = [&]() -> Image {
            if (extension == "tga" || extension == "targa")
                return tga(bytes);
            if (extension == "png")
                return decodePng(data);
            if (extension == "jpg" || extension == "jpeg" || extension == "jpe")
                return *decodeJpeg(data);
            if (extension == "bmp")
                return bitmap(bytes);
            throw std::runtime_error("Unsupported image extension");
        };
        auto image = decode();
        Texture result;
        result.mWidth = image.mWidth;
        result.mHeight = image.mHeight;
        result.mPixels = std::move(image.mPixels);
        return result;
    }

    std::vector<std::uint8_t> unpackRgba(const Texture& texture)
    {
        const auto width = texture.mWidth, height = texture.mHeight;
        const auto& pixels = texture.mPixels;
        if (!width || !height || width > 16384 || height > 16384 || texture.mDepth != 1)
            throw std::runtime_error("Invalid UI texture dimensions");
        const std::size_t bytes = std::size_t(width) * height * 4;
        using F = TextureFormat;
        const F format = texture.mFormat;
        if (format == F::RGBA8)
        {
            if (pixels.size() < bytes)
                throw std::runtime_error("Incomplete RGBA texture");
            return { pixels.begin(), pixels.begin() + bytes };
        }
        const bool bc1 = format == F::BC1 || format == F::BC1Alpha;
        if (!bc1 && format != F::BC2 && format != F::BC3)
            throw std::runtime_error("Expected an RGBA or DXT UI texture");
        const unsigned stride = bc1 ? 8 : 16;
        const unsigned cols = (width + 3) / 4;
        if (pixels.size() < std::size_t(cols) * ((height + 3) / 4) * stride)
            throw std::runtime_error("Incomplete DXT texture");
        std::vector<std::uint8_t> result(bytes);
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < width; ++x)
            {
                const auto* block = pixels.data() + ((y / 4) * cols + x / 4) * stride;
                const auto* rgb = block + stride - 8;
                const unsigned index = (y % 4) * 4 + x % 4;
                const unsigned code = (rgb[4 + y % 4] >> (2 * (x % 4))) & 3;
                const unsigned a = rgb[0] + 256 * rgb[1], b = rgb[2] + 256 * rgb[3];
                auto* target = result.data() + 4 * (y * width + x);
                const bool shortPalette = bc1 && a <= b;
                for (unsigned c = 0; c < 3; ++c)
                {
                    const auto expand = [c](unsigned v) {
                        const auto raw = (v >> (c == 0 ? 11 : c == 1 ? 5 : 0)) & (c == 1 ? 63 : 31);
                        return c == 1 ? (raw << 2 | raw >> 4) : (raw << 3 | raw >> 2);
                    };
                    const auto u = expand(a), v = expand(b);
                    if (code < 2)
                        target[c] = static_cast<std::uint8_t>(code == 0 ? u : v);
                    else if (shortPalette)
                        target[c] = static_cast<std::uint8_t>(code == 2 ? (u + v) / 2 : 0);
                    else
                        target[c] = static_cast<std::uint8_t>(code == 2 ? (2 * u + v) / 3 : (u + 2 * v) / 3);
                }
                target[3] = static_cast<std::uint8_t>(shortPalette && code == 3 && format == F::BC1Alpha ? 0 : 255);
                if (format == F::BC2)
                    target[3] = static_cast<std::uint8_t>(((block[index / 2] >> (4 * (index % 2))) & 15) * 17);
                if (format == F::BC3)
                {
                    const unsigned bit = index * 3;
                    const unsigned offset = 2 + bit / 8;
                    const unsigned alpha = ((block[offset] + 256 * block[offset + 1]) >> (bit % 8)) & 7;
                    const unsigned divisor = block[0] > block[1] ? 7 : 5;
                    if (alpha < 2)
                        target[3] = static_cast<std::uint8_t>(block[alpha]);
                    else if (alpha > divisor)
                        target[3] = static_cast<std::uint8_t>(alpha == 6 ? 0 : 255);
                    else
                        target[3] = static_cast<std::uint8_t>(
                            ((divisor + 1 - alpha) * block[0] + (alpha - 1) * block[1]) / divisor);
                }
            }
        return result;
    }
}
