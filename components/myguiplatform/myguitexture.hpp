#ifndef NUMIDIUM_COMPONENTS_MYGUIPLATFORM_MYGUITEXTURE_H
#define NUMIDIUM_COMPONENTS_MYGUIPLATFORM_MYGUITEXTURE_H

#include <memory>
#include <span>
#include <vector>
#include <cstdint>

#include <MyGUI_ITexture.h>

#include <osg/ref_ptr>

namespace osg
{
    class Texture2D;
}

namespace Resource
{
    class ImageManager;
}

namespace MyGUIPlatform
{

    enum class Blend
    {
        Alpha,
        Additive,
        Premultiplied,
    };

    struct Sampling
    {
        bool mRepeatS = false;
        bool mRepeatT = false;

        unsigned index() const { return unsigned(mRepeatS) + 2 * unsigned(mRepeatT); }
    };

    // Keep the stream identity stable. Publish a new snapshot or increment the revision
    // after updating an atlas on the UI thread, before staging draw calls.
    struct RgbaStream
    {
        std::shared_ptr<const std::vector<std::uint8_t>> mPixels;
        int mWidth = 0;
        int mHeight = 0;
        unsigned mRevision = 0;
    };

    class OSGTexture final : public MyGUI::ITexture
    {
        std::string mName;
        std::shared_ptr<RgbaStream> mStream;
        Resource::ImageManager* mImageManager;

        std::shared_ptr<std::vector<std::uint8_t>> mLockedPixels;
        osg::ref_ptr<osg::Texture2D> mTexture;
        Blend mBlend = Blend::Alpha;
        Sampling mSampling;
        MyGUI::PixelFormat mFormat;
        MyGUI::TextureUsage mUsage;
        size_t mNumElemBytes;

        int mWidth;
        int mHeight;

    public:
        OSGTexture(const std::string& name, Resource::ImageManager* imageManager);
        OSGTexture(osg::Texture2D* texture, Blend blend = Blend::Alpha);
        explicit OSGTexture(std::shared_ptr<RgbaStream> stream);
        ~OSGTexture() override;

        const std::shared_ptr<RgbaStream>& getStream() const { return mStream; }

        Blend getBlend() const { return mBlend; }
        Sampling getSampling() const { return mSampling; }
        std::unique_ptr<OSGTexture> withSettings(Sampling sampling, bool additive) const;

        const std::string& getName() const override { return mName; }

        void createManual(int width, int height, MyGUI::TextureUsage usage, MyGUI::PixelFormat format) override;
        void loadFromFile(const std::string& fname) override;
        void saveToFile(const std::string& fname) override;

        void destroy() override;

        void* lock(MyGUI::TextureUsage access) override;
        void unlock() override;
        bool isLocked() const override { return mLockedPixels != nullptr; }

        int getWidth() const override { return mStream ? mStream->mWidth : mWidth; }
        int getHeight() const override { return mStream ? mStream->mHeight : mHeight; }

        MyGUI::PixelFormat getFormat() const override { return mFormat; }
        MyGUI::TextureUsage getUsage() const override { return mUsage; }
        size_t getNumElemBytes() const override { return mNumElemBytes; }

        MyGUI::IRenderTarget* getRenderTarget() override;

        void setShader(const std::string& shaderName) override;

        /*internal:*/
        osg::Texture2D* getTexture() const { return mTexture.get(); }
    };

    std::unique_ptr<MyGUI::ITexture> createTextureFromJpeg(std::span<const char> data);

}

#endif
