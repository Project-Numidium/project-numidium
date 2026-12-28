#include "myguitexture.hpp"

#include <stdexcept>

#include <osg/Texture2D>

#include <components/sceneutil/textureimage.hpp>
#include <components/debug/debuglog.hpp>
#include <components/render/image.hpp>
#include <components/resource/imagemanager.hpp>

namespace MyGUIPlatform
{

    OSGTexture::OSGTexture(const std::string& name, Resource::ImageManager* imageManager)
        : mName(name)
        , mImageManager(imageManager)
        , mFormat(MyGUI::PixelFormat::Unknow)
        , mUsage(MyGUI::TextureUsage::Default)
        , mNumElemBytes(0)
        , mWidth(0)
        , mHeight(0)
    {
    }

    OSGTexture::OSGTexture(osg::Texture2D* texture, Blend blend)
        : mImageManager(nullptr)
        , mTexture(texture)
        , mBlend(blend)
        , mFormat(MyGUI::PixelFormat::Unknow)
        , mUsage(MyGUI::TextureUsage::Default)
        , mNumElemBytes(0)
        , mWidth(texture->getTextureWidth())
        , mHeight(texture->getTextureHeight())
    {
    }

    OSGTexture::OSGTexture(std::shared_ptr<RgbaStream> stream)
        : OSGTexture("", nullptr)
    {
        mStream = std::move(stream);
        mFormat = MyGUI::PixelFormat::R8G8B8A8;
        mUsage = MyGUI::TextureUsage::Dynamic;
        mNumElemBytes = 4;
    }

    OSGTexture::~OSGTexture() = default;

    std::unique_ptr<OSGTexture> OSGTexture::withSettings(Sampling sampling, bool additive) const
    {
        auto result = std::make_unique<OSGTexture>(*this);
        result->mSampling = sampling;
        if (additive)
            result->mBlend = Blend::Additive;
        return result;
    }

    void OSGTexture::createManual(int width, int height, MyGUI::TextureUsage usage, MyGUI::PixelFormat format)
    {
        if (width <= 0 || height <= 0 || width > 16384 || height > 16384)
            throw std::invalid_argument("Invalid UI texture dimensions");
        size_t numelems = 0;
        switch (format.getValue())
        {
            case MyGUI::PixelFormat::L8:
                numelems = 1;
                break;
            case MyGUI::PixelFormat::L8A8:
                numelems = 2;
                break;
            case MyGUI::PixelFormat::R8G8B8:
                numelems = 3;
                break;
            case MyGUI::PixelFormat::R8G8B8A8:
                numelems = 4;
                break;
            default:
                throw std::invalid_argument("Unsupported UI texture format");
        }
        destroy();
        mStream = std::make_shared<RgbaStream>();
        mWidth = mStream->mWidth = width;
        mHeight = mStream->mHeight = height;
        mFormat = format;
        mUsage = usage;
        mNumElemBytes = numelems;
    }

    void OSGTexture::destroy()
    {
        mLockedPixels.reset();
        mStream.reset();
        mTexture = nullptr;
        mFormat = MyGUI::PixelFormat::Unknow;
        mUsage = MyGUI::TextureUsage::Default;
        mNumElemBytes = 0;
        mWidth = 0;
        mHeight = 0;
    }

    void OSGTexture::loadFromFile(const std::string& fname)
    {
        if (!mImageManager)
            throw std::runtime_error("No imagemanager set");

        osg::ref_ptr<osg::Image> image(SceneUtil::textureImage(mImageManager->getImage(VFS::Path::Normalized(fname))));
        destroy();
        mTexture = new osg::Texture2D(image);
        mTexture->setWrap(osg::Texture::WRAP_S, osg::Texture::CLAMP_TO_EDGE);
        mTexture->setWrap(osg::Texture::WRAP_T, osg::Texture::CLAMP_TO_EDGE);
        mTexture->setTextureWidth(image->s());
        mTexture->setTextureHeight(image->t());
        // disable mip-maps
        mTexture->setFilter(osg::Texture2D::MIN_FILTER, osg::Texture2D::LINEAR);

        mWidth = image->s();
        mHeight = image->t();

        mUsage = MyGUI::TextureUsage::Static;
    }

    void OSGTexture::saveToFile(const std::string& fname)
    {
        Log(Debug::Warning) << "Would save image to file " << fname;
    }

    void* OSGTexture::lock(MyGUI::TextureUsage /*access*/)
    {
        if (!mStream || !mNumElemBytes || !mWidth || !mHeight)
            throw std::runtime_error("Texture was not created manually");
        if (isLocked())
            throw std::runtime_error("Texture already locked");

        mLockedPixels = std::make_shared<std::vector<std::uint8_t>>(size_t(mWidth) * mHeight * mNumElemBytes);
        return mLockedPixels->data();
    }

    void OSGTexture::unlock()
    {
        if (!isLocked())
            throw std::runtime_error("Texture not locked");

        // Publish one immutable revision. Expand packed MyGUI rows without GL row alignment.
        if (mNumElemBytes != 4)
        {
            const std::size_t count = size_t(mWidth) * mHeight;
            auto rgba = std::make_shared<std::vector<std::uint8_t>>(count * 4);
            for (std::size_t i = 0; i < count; ++i)
            {
                const auto* src = mLockedPixels->data() + i * mNumElemBytes;
                auto* dst = rgba->data() + i * 4;
                dst[0] = src[0];
                dst[1] = mNumElemBytes == 3 ? src[1] : src[0];
                dst[2] = mNumElemBytes == 3 ? src[2] : src[0];
                dst[3] = mNumElemBytes == 2 ? src[1] : 255;
            }
            mLockedPixels = std::move(rgba);
        }
        mStream->mPixels = std::move(mLockedPixels);
    }

    // Render-to-texture not currently implemented.
    MyGUI::IRenderTarget* OSGTexture::getRenderTarget()
    {
        return nullptr;
    }

    void OSGTexture::setShader(const std::string& /*shaderName*/)
    {
        Log(Debug::Warning) << "OSGTexture::setShader is not implemented";
    }

    std::unique_ptr<MyGUI::ITexture> createTextureFromJpeg(std::span<const char> data)
    {
        try
        {
            const auto image = Render::decodeJpeg(data);
            auto stream = std::make_shared<RgbaStream>();
            stream->mWidth = image->mWidth;
            stream->mHeight = image->mHeight;
            stream->mPixels = { image, &image->mPixels };
            return std::make_unique<OSGTexture>(std::move(stream));
        }
        catch (const std::exception& e)
        {
            Log(Debug::Warning) << "Invalid save preview: " << e.what();
            return {};
        }
    }
}
