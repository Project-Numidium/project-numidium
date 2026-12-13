#ifndef MWGUI_LOADINGSCREEN_H
#define MWGUI_LOADINGSCREEN_H

#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include <osg/ref_ptr>
#include <osg/Timer>

#include <components/loadinglistener/loadinglistener.hpp>

namespace osgViewer
{
    class Viewer;
}

namespace Resource
{
    class ResourceSystem;
}

namespace MyGUI
{
    class ITexture;
}

namespace LuaV2
{
    class LoadingView;
}

namespace MWGui
{
    class CopyFramebufferToTextureCallback;

    class LoadingScreen : public Loading::Listener
    {
    public:
        LoadingScreen(Resource::ResourceSystem* resourceSystem, osgViewer::Viewer* viewer,
            const std::filesystem::path& resourcePath);
        ~LoadingScreen() override;

        /// Overridden from Loading::Listener, see the Loading::Listener documentation for usage details
        void setLabel(const std::string& label, bool important) override;
        void loadingOn() override;
        void loadingOff() override;
        void setProgressRange(size_t range) override;
        void setProgress(size_t value) override;
        void increaseProgress(size_t increase = 1) override;

        double getTargetFrameRate() const;

        void copyNextFrame();

    private:
        bool needToDrawLoadingScreen();

        void addFrameCopyCallbacks();
        void requestFrameCopy();

        Resource::ResourceSystem* mResourceSystem;
        osg::ref_ptr<osgViewer::Viewer> mViewer;

        double mTargetFrameRate;

        double mLastRenderTime;
        osg::Timer mTimer;
        double mLoadingOnTime;

        bool mImportantLabel;

        int mNestedLoadingCount;

        size_t mProgress;
        size_t mRange = 0;
        std::string mLabel;

        bool mShowWallpaper;
        double mOldIcoMin = 0.0;
        unsigned int mOldIcoMax = 0;

        std::filesystem::path mResourcePath;
        std::unique_ptr<LuaV2::LoadingView> mView;
        bool mViewFailed = false;

        osg::ref_ptr<CopyFramebufferToTextureCallback> mCopyBeforeGui;
        osg::ref_ptr<CopyFramebufferToTextureCallback> mCopyAfterGui;
        std::optional<unsigned int> mCopiedFrame;
        std::shared_ptr<MyGUI::ITexture> mGuiTexture;

        void draw();
        void updateView(double elapsed);
        void handleViewError(const std::exception& error);
    };

}

#endif
