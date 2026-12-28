#include "textureimage.hpp"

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

    const Render::Texture* textureSource(const osg::Image& image)
    {
        const auto* view = dynamic_cast<const TextureImage*>(&image);
        return view ? view->mSource.get() : nullptr;
    }
}
