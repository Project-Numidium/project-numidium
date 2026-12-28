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
    class Image;
    class Texture2D;
    class StateSet;
}

namespace Resource
{
    class ImageManager;
}

namespace MyGUIPlatform
{

    // Immutable RGBA8 snapshot. Keep the stream identity stable across frame changes.
    struct RgbaStream
    {
        std::shared_ptr<const std::vector<std::uint8_t>> mPixels;
        int mWidth = 0;
        int mHeight = 0;
    };

    class OSGTexture final : public MyGUI::ITexture
    {
        std::string mName;
        std::shared_ptr<RgbaStream> mStream;
        Resource::ImageManager* mImageManager;

        osg::ref_ptr<osg::Image> mLockedImage;
        osg::ref_ptr<osg::Texture2D> mTexture;
        osg::ref_ptr<osg::StateSet> mInjectState;
        MyGUI::PixelFormat mFormat;
        MyGUI::TextureUsage mUsage;
        size_t mNumElemBytes;

        int mWidth;
        int mHeight;

    public:
        OSGTexture(const std::string& name, Resource::ImageManager* imageManager);
        OSGTexture(osg::Texture2D* texture, osg::StateSet* injectState = nullptr);
        explicit OSGTexture(std::shared_ptr<RgbaStream> stream);
        ~OSGTexture() override;

        const std::shared_ptr<RgbaStream>& getStream() const { return mStream; }

        osg::StateSet* getInjectState() { return mInjectState; }

        const std::string& getName() const override { return mName; }

        void createManual(int width, int height, MyGUI::TextureUsage usage, MyGUI::PixelFormat format) override;
        void loadFromFile(const std::string& fname) override;
        void saveToFile(const std::string& fname) override;

        void destroy() override;

        void* lock(MyGUI::TextureUsage access) override;
        void unlock() override;
        bool isLocked() const override { return mLockedImage.valid(); }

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

    // Rows stay in the decoder's bottom-up order.
    std::unique_ptr<MyGUI::ITexture> createTextureFromJpeg(std::span<const char> data);

}

#endif
