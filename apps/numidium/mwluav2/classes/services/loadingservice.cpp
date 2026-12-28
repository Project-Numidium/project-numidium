#include "loadingservice.hpp"

#include <MyGUI_RenderManager.h>

#include <components/debug/debuglog.hpp>
#include <components/luav2/runtime.hpp>

#include "../../bindingcontext.hpp"
#include "../../enums/enums.hpp"
#include "../widget.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    LoadingService::LoadingService(Runtime& runtime, UiRuntime& ui, bool skipMenu)
        : mRuntime(runtime)
        , mUi(ui)
        , mSkipMenu(skipMenu)
    {
    }

    void LoadingService::registerService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        auto& context = getBindingContext(*screen);
        lua_newtable(lua);
        const auto addSignal = [&](const char* name, std::shared_ptr<Signal>& signal) {
            signal = std::make_shared<Signal>();
            pushUserdata(lua, signalType, SignalHandle{ screen, signal });
            lua_setfield(lua, -2, name);
        };
        addSignal("LoadingStarted", context.mLoadingStarted);
        addSignal("ProgressChanged", context.mProgressChanged);
        addSignal("LoadingFrame", context.mLoadingFrame);
        addSignal("LoadingFinished", context.mLoadingFinished);

        pushUserdata(lua, screenType, screen);
        setFunction<useLoadingLayer>(lua, "UseLoadingLayer", 1);
        lua_pushboolean(lua, mSkipMenu);
        lua_setfield(lua, -2, "SkipMenu");
        lua_pushlightuserdata(lua, this);
        pushUserdata(lua, screenType, screen);
        setFunction<waitForStartupVideo>(lua, "WaitForStartupVideo", 2);
        lua_newtable(lua);
        lua_pushlightuserdata(lua, this);
        setFunction<index>(lua, "__index", 1);
        lua_pushboolean(lua, false);
        lua_setfield(lua, -2, "__metatable");
        lua_setmetatable(lua, -2);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "LoadingService");
    }

    int LoadingService::useLoadingLayer(lua_State* lua)
    {
        auto& screen = *handle<std::shared_ptr<UiRuntime::Screen>>(lua, lua_upvalueindex(1), screenType);
        if (!screen.mNodes.front()->mChildren.empty())
            throw std::logic_error("Select the loading layer before mounting widgets on UI.Root");
        screen.mLoadingLayer = true;
        return 0;
    }

    int LoadingService::waitForStartupVideo(lua_State* lua)
    {
        auto& service = *static_cast<LoadingService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        const auto& screen = handle<std::shared_ptr<UiRuntime::Screen>>(lua, lua_upvalueindex(2), screenType);
        const auto& video = handle<std::shared_ptr<WidgetNode>>(lua, 2, nodeType);
        if (!service.mStartupOpen || !service.mStartupVideo.expired())
            throw std::logic_error("Queue one startup video before the first loading frame");
        if (!screen->mLoadingLayer || video->mScreen.lock() != screen || video->mKind != WidgetKind::VideoFrame
            || video->mParent != screen->mNodes.front().get() || video->mSource.empty() || video->mLooped)
            throw std::invalid_argument("Expected a non-looping VideoFrame on the loading UI.Root with a source");
        service.mStartupVideo = video;
        return 0;
    }

    bool LoadingService::startupPending() const
    {
        const auto video = mStartupVideo.lock();
        return video && !video->mDestroyed && video->mParent && !video->mLooped
            && (mAwaitingPlaybackResult || video->mPlaybackState == "Pending" || video->mPlaybackState == "Playing");
    }

    int LoadingService::index(lua_State* lua)
    {
        const auto& service = *static_cast<LoadingService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        const auto& status = service.mStatus;
        const auto key = checkString(lua, 2);
        if (key == "IsLoading")
            lua_pushboolean(lua, service.mActive);
        else if (key == "Stage")
            pushLoadingStage(lua, status.mStage);
        else if (key == "Progress")
            lua_pushnumber(lua, status.mProgress);
        else if (key == "Label")
            pushString(lua, status.mLabel);
        else if (key == "FileName" && !status.mFile.empty())
            pushString(lua, status.mFile);
        else if (key == "Background" && service.mBackground)
            service.mBackground.push(lua);
        else if (key == "Elapsed")
            lua_pushnumber(lua, service.mElapsed);
        else if (key == "CenterPanel")
            lua_pushboolean(lua, status.mCentered);
        else if (key == "StretchBackground")
            lua_pushboolean(lua, status.mStretch);
        else
            lua_pushnil(lua);
        return 1;
    }

    void LoadingService::draw(LoadingStatus status, double elapsed, const std::shared_ptr<MyGUI::ITexture>& background)
    {
        if (mRuntime.busy())
            return;
        mStartupOpen = false;
        flushPendingFinish();
        const bool starting = !mActive;
        const bool changed = starting || mStatus != status || static_cast<bool>(mBackground) != (background != nullptr);
        mStatus = std::move(status);
        mElapsed = elapsed;
        mActive = true;

        mRuntime.withState([&](lua_State* lua) {
            const auto size = MyGUI::RenderManager::getInstance().getViewSize();
            mUi.setViewportSize(size.width, size.height);
            if (startupPending())
                mUi.dispatchInput(lua, true);
            if (!background)
                mBackground = {};
            else if (!mBackground)
            {
                pushUserdata(lua, imageResourceType, ImageResource{ background, size, false });
                mBackground = RegistryRef(lua, -1);
                lua_pop(lua, 1);
            }

            // Blocking loads have no normal frame loop. Only advance the loading UI.
            for (const auto& screen : mUi.mScreens)
            {
                auto& context = screen->mContext;
                if (!context.mLoadingStarted)
                    continue;
                if (starting)
                    context.mLoadingStarted->emit(lua);
                if (changed)
                    context.mProgressChanged->emit(lua);
                context.mLoadingFrame->emit(lua, elapsed);
                if (screen->mLoadingLayer)
                {
                    // Committing may finish a movie. Let the next LoadingFrame callback
                    // see Ended/Failed and select another source on the same VideoFrame.
                    if (const auto video = mStartupVideo.lock(); video && video->mScreen.lock() == screen)
                        mAwaitingPlaybackResult = video->mPlaybackState == "Pending" || video->mPlaybackState == "Playing";
                    screen->commit(true);
                    if (starting)
                        Log(Debug::Verbose) << "Showing Luau loading screen with "
                                            << (background ? "a captured scene" : "splash artwork");
                }
            }
        });
    }

    void LoadingService::finish()
    {
        if (!mActive)
            return;
        if (mRuntime.busy())
        {
            mPendingFinish = true;
            return;
        }
        mActive = false;
        mPendingFinish = false;
        mStatus = {};
        mElapsed = 0;
        mBackground = {};
        mRuntime.withState([&](lua_State* lua) {
            for (const auto& screen : mUi.mScreens)
            {
                if (screen->mContext.mLoadingFinished)
                    screen->mContext.mLoadingFinished->emit(lua);
                if (screen->mLoadingLayer)
                    screen->commit(false);
            }
        });
    }

    void LoadingService::flushPendingFinish()
    {
        if (mPendingFinish)
            finish();
    }
}
