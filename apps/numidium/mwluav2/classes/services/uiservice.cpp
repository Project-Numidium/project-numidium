#include "uiservice.hpp"

#include "windowlayouts.hpp"

#include "../../enums/enums.hpp"
#include "../widget.hpp"

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwgui/windowmanagerimp.hpp"
#include "../../../mwgui/hud.hpp"
#include "../../../mwworld/datetimemanager.hpp"

#include <components/settings/values.hpp>

#include <MyGUI_InputManager.h>
#include <MyGUI_LayerManager.h>
#include <MyGUI_Widget.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <utility>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    struct InputCapture
    {
        std::weak_ptr<WidgetNode> mRoot;
        std::weak_ptr<WidgetNode> mReturnFocus;
        std::optional<MWBase::CursorMode> mCursor;
        bool mOverNative = false;
        bool mAllowSaving = false;
        bool mPause = false;
        bool mReleased = false;
    };

    namespace
    {
        constexpr char captureType[] = "LuaV2.InputCapture";
        using Token = std::weak_ptr<InputCapture>;

        int usePassiveOverlayLayer(lua_State* lua)
        {
            auto& screen = *handle<std::shared_ptr<UiRuntime::Screen>>(lua, lua_upvalueindex(1), screenType);
            if (!screen.mContext.mApplication)
                throw std::logic_error("Only application CLIENT scripts can use the passive overlay layer");
            screen.selectLayer(UiLayer::PassiveOverlay);
            return 0;
        }

        int release(lua_State* lua);
        int getPointerPosition(lua_State* lua);
        int isPointOverUI(lua_State* lua);
        int isNativeUiActive(lua_State* lua);
        int isHudVisible(lua_State* lua);
        int isFullHelpEnabled(lua_State* lua);
        int setCrosshairHighlighted(lua_State* lua);
        int isPaused(lua_State* lua);

        // UI histories share a bounded line format. Scripts supply an identifier, never a path.
        std::filesystem::path historyPath(lua_State* lua)
        {
            const auto& runtime = *static_cast<UiRuntime*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto key = checkString(lua, 2);
            if (runtime.mUserData.empty() || key.empty() || key.size() > 96 || key.find('.') == key.npos
                || key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") != key.npos)
                throw std::invalid_argument("Expected a namespaced history identifier");
            return runtime.mUserData / ("history-" + std::string(key) + ".txt");
        }

        void pushLines(lua_State* lua, const std::filesystem::path& path, int limit)
        {
            std::ifstream input(path);
            lua_newtable(lua);
            int index = 0;
            for (std::string line; index < limit && std::getline(input, line);)
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                if (!line.empty() && line.size() <= 512)
                {
                    pushString(lua, line);
                    lua_rawseti(lua, -2, ++index);
                }
            }
        }

        constexpr int maxHistory = 4096;

        int getHistory(lua_State* lua)
        {
            pushLines(lua, historyPath(lua), maxHistory);
            return 1;
        }

        int saveHistory(lua_State* lua)
        {
            const auto path = historyPath(lua);
            luaL_checktype(lua, 3, LUA_TTABLE);
            const int count = lua_objlen(lua, 3);
            if (count > maxHistory)
                throw std::invalid_argument("History exceeds maximum length");
            std::string content;
            for (int i = 1; i <= count; ++i)
            {
                lua_rawgeti(lua, 3, i);
                const auto line = checkString(lua, -1);
                if (line.size() > 512 || line.find_first_of("\r\n") != line.npos)
                    throw std::invalid_argument("Expected a single history line up to 512 bytes");
                content.append(line).push_back('\n');
                lua_pop(lua, 1);
            }
            std::ofstream output(path, std::ios::binary);
            output << content;
            output.close();
            lua_pushboolean(lua, !output.fail());
            return 1;
        }
    }

    void UiService::registerService(lua_State* lua, const std::shared_ptr<Screen>& screen, UiRuntime& runtime)
    {
        if (luaL_newmetatable(lua, captureType))
        {
            lua_newtable(lua);
            setFunction<release>(lua, "Release");
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "__index");
            lua_pushboolean(lua, false);
            lua_setfield(lua, -2, "__metatable");
            lua_setreadonly(lua, -1, true);
        }
        lua_pop(lua, 1);

        lua_newtable(lua);
        lua_pushlightuserdata(lua, this);
        pushUserdata(lua, screenType, screen);
        setFunction<captureInput>(lua, "CaptureInput", 2);
        pushUserdata(lua, screenType, screen);
        setFunction<getFocusedWidget>(lua, "GetFocusedWidget", 1);
        pushUserdata(lua, screenType, screen);
        setFunction<usePassiveOverlayLayer>(lua, "UsePassiveOverlayLayer", 1);
        lua_pushlightuserdata(lua, this);
        setFunction<isInputCaptured>(lua, "IsInputCaptured", 1);
        setFunction<getPointerPosition>(lua, "GetPointerPosition");
        setFunction<isPointOverUI>(lua, "IsPointOverUI");
        setFunction<isNativeUiActive>(lua, "IsNativeUIActive");
        setFunction<isHudVisible>(lua, "IsHUDVisible");
        setFunction<isFullHelpEnabled>(lua, "IsFullHelpEnabled");
        setFunction<setCrosshairHighlighted>(lua, "SetCrosshairHighlighted");
        setFunction<isPaused>(lua, "IsPaused");
        registerWindowLayouts(lua);
        const auto limit = std::min<std::size_t>(Settings::general().mConsoleHistoryBufferSize.get(), maxHistory);
        lua_pushinteger(lua, static_cast<int>(limit));
        lua_setfield(lua, -2, "HistoryLimit");
        lua_pushlightuserdata(lua, &runtime);
        setFunction<getHistory>(lua, "GetHistory", 1);
        lua_pushlightuserdata(lua, &runtime);
        setFunction<saveHistory>(lua, "SaveHistory", 1);
        if (!screen->mContext.mApplication && !runtime.mMultiplayer && !runtime.mStartupScript.empty())
        {
            pushLines(lua, std::exchange(runtime.mStartupScript, {}), 4096);
            lua_setfield(lua, -2, "StartupCommands");
        }
        if (screen->mContext.mApplication)
        {
            auto& blocked = screen->mContext.mNativeCloseBlocked;
            blocked = std::make_shared<Signal>();
            pushUserdata(lua, signalType, SignalHandle{ screen, blocked });
            lua_setfield(lua, -2, "NativeCloseBlocked");
        }
        else
        {
            screen->mNotification = std::make_shared<Signal>();
            pushUserdata(lua, signalType, SignalHandle{ screen, screen->mNotification });
            lua_setfield(lua, -2, "Notification");
        }
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "UIService");
    }

    namespace
    {
        MWGui::WindowManager& windows()
        {
            return static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager());
        }

        bool attached(const WidgetNode& widget)
        {
            for (auto* node = &widget; node; node = node->mParent)
            {
                if (node->mDestroyed || !node->mVisible || !node->mEnabled)
                    return false;
                if (node->mKind == WidgetKind::Root)
                    return true;
            }
            return false;
        }

        bool within(const WidgetNode& widget, const WidgetNode& root)
        {
            for (auto* node = &widget; node; node = node->mParent)
                if (node == &root)
                    return true;
            return false;
        }

        std::shared_ptr<WidgetNode> focusedWidget()
        {
            auto* focus = MyGUI::InputManager::getInstance().getKeyFocusWidget();
            for (; focus; focus = focus->getParent())
                if (const auto* node = focus->getUserData<WidgetNode*>(false))
                    return (*node)->weak_from_this().lock();
            return {};
        }

        int release(lua_State* lua)
        {
            if (const auto capture = handle<Token>(lua, 1, captureType).lock())
                capture->mReleased = true;
            return 0;
        }

        int getPointerPosition(lua_State* lua)
        {
            const auto point = MyGUI::InputManager::getInstance().getMousePosition();
            lua_pushinteger(lua, point.left);
            lua_pushinteger(lua, point.top);
            return 2;
        }

        int isPointOverUI(lua_State* lua)
        {
            const auto x = std::floor(checkNumber(lua, 2));
            const auto y = std::floor(checkNumber(lua, 3));
            if (!(x >= 0 && x <= INT_MAX && y >= 0 && y <= INT_MAX))
                throw std::invalid_argument("Expected non-negative UI coordinates");
            auto* target = MyGUI::LayerManager::getInstance().getWidgetFromPoint(static_cast<int>(x), static_cast<int>(y));
            // Input capture enables the screen root to shield underlying native windows.
            // That transparent backdrop has no control at the pointer.
            if (target)
            {
                auto* node = target->getUserData<WidgetNode*>(false);
                if (node && !(*node)->mParent && !(*node)->picksInput())
                    target = nullptr;
            }
            const auto* hud = windows().getHud();
            lua_pushboolean(lua, target && (!hud || target != hud->mMainWidget));
            return 1;
        }

        int isNativeUiActive(lua_State* lua)
        {
            lua_pushboolean(lua, windows().isNativeGuiMode());
            return 1;
        }

        int isHudVisible(lua_State* lua)
        {
            const auto* hud = windows().getHud();
            lua_pushboolean(lua, hud && hud->isVisible());
            return 1;
        }

        int isFullHelpEnabled(lua_State* lua)
        {
            lua_pushboolean(lua, windows().getFullHelp());
            return 1;
        }

        int setCrosshairHighlighted(lua_State* lua)
        {
            const bool highlighted = checkBoolean(lua, 2);
            if (auto* hud = windows().getHud())
                hud->setCrosshairHighlighted(highlighted);
            return 0;
        }

        int isPaused(lua_State* lua)
        {
            const auto& env = MWBase::Environment::get();
            lua_pushboolean(lua,
                env.getStateManager()->getState() == MWBase::StateManager::State_Running
                    && env.getWorld()->getTimeManager()->isPaused());
            return 1;
        }
    }

    int UiService::captureInput(lua_State* lua)
    {
        auto& service = *static_cast<UiService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        const auto& screen = handle<std::shared_ptr<Screen>>(lua, lua_upvalueindex(2), screenType);
        const auto& root = handle<std::shared_ptr<WidgetNode>>(lua, 2, nodeType);
        if (screen->mLayer == UiLayer::PassiveOverlay)
            throw std::logic_error("Passive overlays cannot capture input");
        if (root->mScreen.lock() != screen || !attached(*root))
            throw std::invalid_argument("CaptureInput requires a visible, enabled widget attached to this UI.Root");

        auto capture = std::make_shared<InputCapture>();
        capture->mRoot = root;
        capture->mReturnFocus = focusedWidget();
        std::shared_ptr<WidgetNode> focus;
        if (!lua_isnoneornil(lua, 3))
        {
            luaL_checktype(lua, 3, LUA_TTABLE);
            if (lua_getfield(lua, 3, "CursorMode") != LUA_TNIL)
                capture->mCursor = readCursorMode(lua, -1);
            lua_pop(lua, 1);
            if (lua_getfield(lua, 3, "Pause") != LUA_TNIL)
                capture->mPause = checkBoolean(lua, -1);
            lua_pop(lua, 1);
            if (screen->mContext.mApplication)
            {
                if (lua_getfield(lua, 3, "OverNativeUI") != LUA_TNIL)
                    capture->mOverNative = checkBoolean(lua, -1);
                lua_pop(lua, 1);
                if (lua_getfield(lua, 3, "AllowSaving") != LUA_TNIL)
                    capture->mAllowSaving = checkBoolean(lua, -1);
                lua_pop(lua, 1);
            }
            if (lua_getfield(lua, 3, "InitialFocus") != LUA_TNIL)
            {
                focus = handle<std::shared_ptr<WidgetNode>>(lua, -1, nodeType);
                if (!focus->mSelectable || !attached(*focus) || !within(*focus, *root))
                    throw std::invalid_argument("InitialFocus must be a selectable widget inside the capture");
            }
            lua_pop(lua, 1);
        }
        service.prune();
        // Replacing a dialog in one frame must not move focus back to the old dialog.
        if (auto returning = service.mRestore.lock())
        {
            capture->mReturnFocus = returning;
            service.mRestore.reset();
        }
        pushUserdata(lua, captureType, Token(capture));
        service.mStack.push_back(std::move(capture));
        if (focus)
            focus->mFocusRequested = true;
        return 1;
    }

    int UiService::getFocusedWidget(lua_State* lua)
    {
        const auto& screen = handle<std::shared_ptr<Screen>>(lua, lua_upvalueindex(1), screenType);
        const auto focus = focusedWidget();
        if (focus && focus->mScreen.lock() == screen && attached(*focus))
            focus->mHandle.push(lua);
        else
            lua_pushnil(lua);
        return 1;
    }

    int UiService::isInputCaptured(lua_State* lua)
    {
        auto& service = *static_cast<UiService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        service.prune();
        lua_pushboolean(lua, !service.mStack.empty());
        return 1;
    }

    void UiService::prune()
    {
        for (auto it = mStack.begin(); it != mStack.end();)
        {
            const auto& capture = **it;
            const auto root = capture.mRoot.lock();
            if (!capture.mReleased && root && attached(*root))
            {
                ++it;
                continue;
            }
            // A parent can close before its child. Keep the original return target in that case.
            if (auto next = std::next(it); next != mStack.end())
                (*next)->mReturnFocus = capture.mReturnFocus;
            else
                mRestore = capture.mReturnFocus;
            it = mStack.erase(it);
        }
    }

    void UiService::update()
    {
        prune();
        auto& manager = windows();
        const auto mode = manager.getMode();
        const bool overNative = !mStack.empty() && mStack.front()->mOverNative;
        const bool nativeWindow = mode != MWGui::GM_None && !manager.scriptDialogRevision()
            && !(mode == MWGui::GM_Inventory && manager.showsScriptInventory());
        // A title capture can opt into input over the loading wallpaper to cancel preparation.
        const bool loading = mode == MWGui::GM_Loading || (mode == MWGui::GM_LoadingWallpaper && !overNative);
        mSuspended = manager.isInteractiveMessageBoxActive() || manager.isPostProcessorHudVisible()
            || MyGUI::InputManager::getInstance().isModalAny() || loading || (nativeWindow && !overNative);

        auto previous = std::move(mActive);
        if (!mSuspended && !mStack.empty())
            mActive = mStack.back();

        manager.setUiInputCaptured(mActive != nullptr, overNative, mActive && mStack.front()->mAllowSaving);
        if (mActive)
        {
            auto& input = *MWBase::Environment::get().getInputManager();
            if (mActive->mCursor)
            {
                if (input.getCursorMode() != *mActive->mCursor)
                    input.setCursorMode(*mActive->mCursor);
                MWBase::Environment::get().getWindowManager()->setCursorVisible(
                    *mActive->mCursor != MWBase::CursorMode::Locked);
            }
            else if (previous != mActive || input.getCursorMode() == MWBase::CursorMode::Locked)
                input.changeInputMode(true);
        }
    }

    void UiService::restoreFocus()
    {
        if (mSuspended)
            return;
        const auto* root = modalRoot();
        const auto restore = mRestore.lock();
        mRestore.reset();
        if (restore && attached(*restore) && restore->mSelectable && (!root || within(*restore, *root)))
        {
            if (restore->mWidget && restore->mWidget->getInheritedVisible() && restore->mWidget->getInheritedEnabled())
                windows().setKeyFocusWidget(restore->mWidget);
        }
        if (!root)
            return;
        const auto selected = focusedWidget();
        if (selected && attached(*selected) && within(*selected, *root))
            return;

        // Keyboard and controller navigation need a starting point when the caller omitted InitialFocus.
        const auto screen = root->mScreen.lock();
        for (const auto& node : screen->mNodes)
            if (node->mSelectable && node->mWidget && node->mWidget->getInheritedVisible()
                && node->mWidget->getInheritedEnabled() && within(*node, *root))
            {
                windows().setKeyFocusWidget(node->mWidget);
                return;
            }
        if (selected)
            windows().setKeyFocusWidget(nullptr);
    }

    bool UiService::hasCapture(const Screen& screen) const
    {
        const auto* root = modalRoot();
        return root && root->mScreen.lock().get() == &screen;
    }

    bool UiService::acceptsInput(const Screen& screen) const
    {
        return screen.mLayer != UiLayer::PassiveOverlay && !mSuspended && (!mActive || hasCapture(screen));
    }

    bool UiService::acceptsInput(const WidgetNode& node) const
    {
        const auto* root = modalRoot();
        return !mSuspended && (!root || within(node, *root));
    }

    WidgetNode* UiService::modalRoot() const
    {
        return mActive ? mActive->mRoot.lock().get() : nullptr;
    }

    bool UiService::pauseRequested() const
    {
        return std::ranges::any_of(mStack, [](const auto& entry) { return entry->mPause && !entry->mReleased; });
    }

    void UiService::endWorld()
    {
        clear();
        windows().setUiInputCaptured(false);
    }

    void UiService::clear()
    {
        mStack.clear();
        mActive.reset();
        mRestore.reset();
        mSuspended = false;
    }
}
