#ifndef NUMIDIUM_MWLUAV2_CLASSES_UI_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_UI_HPP

#include <filesystem>
#include <memory>
#include <functional>
#include <string>
#include <set>
#include <vector>

#include <SDL3/SDL_scancode.h>

#include "services/settingsstore.hpp"

struct lua_State;
struct SDL_Window;
union SDL_Event;

namespace VFS
{
    class Manager;
}

namespace LuaV2
{
    class Client;
    class Runtime;
    class RuntimeSignal;
    class Bindings;
    class UserInput;
    class UiService;
    class CursorService;
    class LoadingService;

    class PlayerControlService;
    class UiRuntime
    {
    public:
        struct Screen;

        explicit UiRuntime(const VFS::Manager* vfs);
        void setViewportSize(int width, int height);
        bool queueNotification(const std::string& text);
        void notifyStateChanged() { mStateChanged = true; }
        void notifyPlayerDeathFinished() { mPlayerDeathFinished = true; }
        void notifyNativeCloseBlocked() { mNativeCloseBlocked = true; }
        void dispatchLifecycleEvents(lua_State* lua);
        void initializeInput(SDL_Window* window);
        void observeInput(const SDL_Event& event);
        void dispatchInput(lua_State* lua, bool loadingOnly = false);
        void preRender(lua_State* lua, float dt);
        void clear();
        bool pauseRequested() const;
        void endWorld();
        std::filesystem::path mStartupScript;
        PlayerControlService* mActions = nullptr;
        std::filesystem::path mUserData;
        bool mMultiplayer = false;
        std::unique_ptr<RuntimeSignal> mWorldInput;
        bool mInventoryEnabled = false;
        bool mDialoguesEnabled = false;
        bool mInventoryRequested = false;
        std::function<bool(const std::string&)> mOpenContainer;
        ~UiRuntime();

    private:
        friend class Client;
        friend class Bindings;
        std::unique_ptr<Runtime> mWorldScope;
        friend class LoadingService;
        class WidgetInput;

        std::shared_ptr<Screen> createScreen(bool application);
        static int getViewportSize(lua_State* lua);
        void pushUi(lua_State* lua, const std::shared_ptr<Screen>& screen, int require);
        void registerUiTypes(lua_State* lua);

        const VFS::Manager* mVfs;
        std::unique_ptr<UserInput> mUserInput;
        std::unique_ptr<UiService> mUiService;
        std::unique_ptr<WidgetInput> mWidgetInput;
        std::unique_ptr<CursorService> mCursors;
        std::vector<std::shared_ptr<Screen>> mScreens;
        SettingsStore mSettings;
        std::set<SDL_Scancode> mRebindKeys;
        bool mSuppressRebindText = false;
        bool mStateChanged = false;
        bool mPlayerDeathFinished = false;
        bool mNativeCloseBlocked = false;
        int mViewportWidth = 0;
        int mViewportHeight = 0;
    };
}

#endif
