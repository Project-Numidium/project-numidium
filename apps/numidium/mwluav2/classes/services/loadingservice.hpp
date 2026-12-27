#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_LOADINGSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_LOADINGSERVICE_HPP

#include "../ui.hpp"

#include <components/lua/binding.hpp>

namespace MyGUI
{
    class ITexture;
}

namespace LuaV2
{
    enum class LoadingStage;
    struct WidgetNode;

    struct LoadingStatus
    {
        LoadingStage mStage{};
        std::string mLabel;
        std::string mFile;
        double mProgress = 0;
        bool mCentered = false;
        bool mStretch = false;

        bool operator==(const LoadingStatus&) const = default;
    };

    class LoadingService
    {
    public:
        LoadingService(Runtime& runtime, UiRuntime& ui, bool skipMenu);
        bool startupPending() const;
        void endStartup()
        {
            mStartupVideo.reset();
            mStartupOpen = false;
        }
        void registerService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
        void draw(LoadingStatus status, double elapsed, const std::shared_ptr<MyGUI::ITexture>& background);
        void finish();
        void flushPendingFinish();

    private:
        static int index(lua_State* lua);
        static int useLoadingLayer(lua_State* lua);
        static int waitForStartupVideo(lua_State* lua);

        Runtime& mRuntime;
        UiRuntime& mUi;
        const bool mSkipMenu;
        bool mStartupOpen = true;
        bool mAwaitingPlaybackResult = false;
        std::weak_ptr<WidgetNode> mStartupVideo;
        LoadingStatus mStatus;
        LuaUtil::Binding::RegistryRef mBackground;
        double mElapsed = 0;
        bool mActive = false;
        bool mPendingFinish = false;
    };
}

#endif
