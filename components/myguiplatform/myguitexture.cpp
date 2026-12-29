#include "myguitexture.hpp"

#include <stdexcept>


#include <components/debug/debuglog.hpp>
#include <components/render/image.hpp>
#include <components/resource/imagemanager.hpp>

namespace MyGUIPlatform
{

    GuiTexture::GuiTexture(const std::string& name, Resource::ImageManager* imageManager)
        : mName(name)
        , mImageManager(imageManager)
        , mFormat(MyGUI::PixelFormat::Unknow)
        , mUsage(MyGUI::TextureUsage::Default)
        , mNumElemBytes(0)
        , mWidth(0)
        , mHeight(0)
    {
    }

    GuiTexture::GuiTexture(Render::UiTexturePtr texture, Blend blend)
        : mImageManager(nullptr)
        , mTexture(texture)
        , mBlend(blend)
        , mFormat(MyGUI::PixelFormat::Unknow)
        , mUsage(MyGUI::TextureUsage::Default)
        , mNumElemBytes(0)
        , mWidth(texture->mWidth)
        , mHeight(texture->mHeight)
    {
    }

    GuiTexture::GuiTexture(std::shared_ptr<RgbaStream> stream)
        : GuiTexture("", nullptr)
    {
        mStream = std::move(stream);
        mFormat = MyGUI::PixelFormat::R8G8B8A8;
        mUsage = MyGUI::TextureUsage::Dynamic;
        mNumElemBytes = 4;
    }

    GuiTexture::~GuiTexture() = default;

    std::unique_ptr<GuiTexture> GuiTexture::withSettings(Sampling sampling, bool additive) const
    {
        auto result = std::make_unique<GuiTexture>(*this);
        result->mSampling = sampling;
        if (additive)
            result->mBlend = Blend::Additive;
        return result;
    }

    void GuiTexture::createManual(int width, int height, MyGUI::TextureUsage usage, MyGUI::PixelFormat format)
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

    void GuiTexture::destroy()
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

    void GuiTexture::loadFromFile(const std::string& fname)
    {
        if (!mImageManager)
            throw std::runtime_error("No imagemanager set");

        auto image = mImageManager->getImage(VFS::Path::Normalized(fname));
        if (!image)
            throw std::runtime_error("Missing UI texture " + fname);
        destroy();
        mTexture = std::make_shared<Render::UiTexture>(image);
        mWidth = image->mWidth;
        mHeight = image->mHeight;
        mUsage = MyGUI::TextureUsage::Static;
    }

    void GuiTexture::saveToFile(const std::string& fname)
    {
        Log(Debug::Warning) << "Would save image to file " << fname;
    }

    void* GuiTexture::lock(MyGUI::TextureUsage /*access*/)
    {
        if (!mStream || !mNumElemBytes || !mWidth || !mHeight)
            throw std::runtime_error("Texture was not created manually");
        if (isLocked())
            throw std::runtime_error("Texture already locked");

        mLockedPixels = std::make_shared<std::vector<std::uint8_t>>(size_t(mWidth) * mHeight * mNumElemBytes);
        return mLockedPixels->data();
    }

    void GuiTexture::unlock()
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
    MyGUI::IRenderTarget* GuiTexture::getRenderTarget()
    {
        return nullptr;
    }

    void GuiTexture::setShader(const std::string& /*shaderName*/)
    {
        Log(Debug::Warning) << "GuiTexture::setShader is not implemented";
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
            return std::make_unique<GuiTexture>(std::move(stream));
        }
        catch (const std::exception& e)
        {
            Log(Debug::Warning) << "Invalid save preview: " << e.what();
            return {};
        }
    }
}
