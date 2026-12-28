#ifndef MWGUI_LOADINGSCREEN_H
#define MWGUI_LOADINGSCREEN_H

#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include <components/misc/framestats.hpp>
#include <osg/ref_ptr>

#include <components/loadinglistener/loadinglistener.hpp>

namespace MyGUIPlatform
{
    struct RgbaStream;
}

namespace SceneUtil
{
    class FrameLoop;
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
    class LoadingService;
    enum class LoadingStage;
}

namespace MWGui
{

    class LoadingScreen : public Loading::Listener
    {
    public:
        LoadingScreen(Resource::ResourceSystem* resourceSystem, SceneUtil::FrameLoop* viewer);
        void setLoadingService(LuaV2::LoadingService* service) { mLoadingService = service; }
        ~LoadingScreen() override;

        /// Overridden from Loading::Listener, see the Loading::Listener documentation for usage details
        void setLabel(const std::string& label, bool important) override;
        void setContentFile(const std::string& file) override;
        void loadingOn() override;
        void loadingOff() override;
        void setProgressRange(size_t range) override;
        void setProgress(size_t value) override;
        void increaseProgress(size_t increase = 1) override;

        double getTargetFrameRate() const;

        // Commit the loading UI during a normal frame without starting a nested render.
        void updateForFrame(const std::string& label, double fraction, const std::string& file);
        void copyNextFrame();

    private:
        bool needToDrawLoadingScreen();

        std::shared_ptr<MyGUIPlatform::RgbaStream> createBackdrop();
        void requestFrameCopy();

        Resource::ResourceSystem* mResourceSystem;
        osg::ref_ptr<SceneUtil::FrameLoop> mViewer;

        double mTargetFrameRate;

        Misc::FrameClock::time_point mLastRenderTime = Misc::FrameClock::now();
        Misc::FrameClock::time_point mLoadingOnTime = mLastRenderTime;

        bool mImportantLabel;

        int mNestedLoadingCount;

        size_t mProgress;
        size_t mRange = 0;
        std::string mLabel;
        LuaV2::LoadingStage mStage{};
        std::string mWorldLabel;
        std::string mWorldFile;
        double mWorldProgress = 0;
        double mDisplayedProgress = 0;

        bool mShowWallpaper;

        LuaV2::LoadingService* mLoadingService = nullptr;

        std::optional<unsigned int> mCopiedFrame;
        std::shared_ptr<MyGUI::ITexture> mGuiTexture;

        void draw();
        void updateView(double elapsed);
        void handleViewError(const std::exception& error);
    };

}

#endif
