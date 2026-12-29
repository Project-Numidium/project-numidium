#include "textureimage.hpp"

#include <algorithm>
#include <stdexcept>

namespace SceneUtil
{
    namespace
    {
        class TextureImage final : public osg::Image
        {
        public:
            Render::TexturePtr mSource;
        };

        GLenum pixelFormat(Render::TextureFormat format)
        {
            using Format = Render::TextureFormat;
            switch (format)
            {
                case Format::RGBA8:
                    return GL_RGBA;
                case Format::BC1:
                    return GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
                case Format::BC1Alpha:
                    return GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
                case Format::BC2:
                    return GL_COMPRESSED_RGBA_S3TC_DXT3_EXT;
                case Format::BC3:
                    return GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
                case Format::BC4:
                    return 0x8dbb;
                case Format::BC5:
                    return 0x8dbd;
                case Format::BC7:
                    return 0x8e8c;
            }
            throw std::runtime_error("Unsupported texture format");
        }
    }

    osg::ref_ptr<osg::Image> textureImage(Render::TexturePtr texture)
    {
        osg::ref_ptr<TextureImage> image = new TextureImage;
        const auto format = pixelFormat(texture->mFormat);
        image->setImage(texture->mWidth, texture->mHeight, texture->mDepth, format, format, GL_UNSIGNED_BYTE,
            const_cast<unsigned char*>(texture->mPixels.data()), osg::Image::NO_DELETE, 1);
        image->setOrigin(texture->mBottomLeft ? osg::Image::BOTTOM_LEFT : osg::Image::TOP_LEFT);
        image->setFileName(texture->mName);
        image->setMipmapLevels(texture->mMipOffsets);
        image->mSource = std::move(texture);
        return image;
    }

    Render::TexturePtr retainTexture(const osg::Image& image)
    {
        if (const auto* view = dynamic_cast<const TextureImage*>(&image))
            return view->mSource;
        if (!image.data() || image.s() <= 0 || image.t() <= 0 || image.r() != 1)
            return {};
        auto result = std::make_shared<Render::Texture>();
        result->mWidth = image.s();
        result->mHeight = image.t();
        result->mName = image.getFileName();
        result->mBottomLeft = image.getOrigin() == osg::Image::BOTTOM_LEFT;
        if (image.isCompressed())
        {
            switch (image.getPixelFormat())
            {
                case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
                    result->mFormat = Render::TextureFormat::BC1;
                    break;
                case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:
                    result->mFormat = Render::TextureFormat::BC1Alpha;
                    break;
                case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
                    result->mFormat = Render::TextureFormat::BC2;
                    break;
                case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
                    result->mFormat = Render::TextureFormat::BC3;
                    break;
                default:
                    throw std::runtime_error("Unsupported compressed image");
            }
            result->mMipOffsets = image.getMipmapLevels();
            result->mPixels.assign(image.data(), image.data() + image.getTotalSizeInBytesIncludingMipmaps());
            return result;
        }
        result->mPixels.resize(std::size_t(image.s()) * image.t() * 4);
        auto dest = result->mPixels.begin();
        for (int y = 0; y < image.t(); ++y)
            for (int x = 0; x < image.s(); ++x)
            {
                const auto color = image.getColor(x, y);
                for (unsigned i = 0; i < 4; ++i)
                    *dest++ = static_cast<std::uint8_t>(std::clamp(color[i], 0.f, 1.f) * 255.f + .5f);
            }
        return result;
    }
}
