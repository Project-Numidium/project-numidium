#ifndef OPENMW_MWLUAV2_CLASSES_UI_HPP
#define OPENMW_MWLUAV2_CLASSES_UI_HPP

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
    class Bindings;
    class UserInput;
    class CursorService;
    class LoadingView;

    class UiRuntime
    {
    public:
        struct Screen;

        explicit UiRuntime(const VFS::Manager* vfs);
        void setViewportSize(int width, int height);
        bool hasTitle() const;
        static bool claimTitle(Screen& screen);
        static void releaseTitle(Screen& screen);
        void menuStateChanged(lua_State* lua);
        void requestOptions() { mOptionsRequested = true; }
        void requestLoadMenu() { mLoadRequested = true; }
        void requestSaveMenu() { mSaveRequested = true; }
        void initializeInput(SDL_Window* window);
        void observeInput(const SDL_Event& event);
        void dispatchInput(lua_State* lua, bool mainMenu);
        void preRender(lua_State* lua, float dt, bool mainMenu);
        void clear();
        ~UiRuntime();

    private:
        friend class Bindings;
        friend class LoadingView;
        class WidgetInput;

        std::shared_ptr<Screen> createScreen(lua_State* lua, bool menu);
        static int getViewportSize(lua_State* lua);
        void pushUi(lua_State* lua, const std::shared_ptr<Screen>& screen);
        void registerUiTypes(lua_State* lua);
        void pushLoadingUi(lua_State* lua);
        void commitLoadingUi(bool visible);

        const VFS::Manager* mVfs;
        std::unique_ptr<UserInput> mUserInput;
        std::unique_ptr<WidgetInput> mWidgetInput;
        std::unique_ptr<CursorService> mCursors;
        std::vector<std::shared_ptr<Screen>> mScreens;
        SettingsStore mSettings;
        std::set<SDL_Scancode> mRebindKeys;
        bool mSuppressRebindText = false;
        bool mOptionsRequested = false;
        bool mLoadRequested = false;
        bool mSaveRequested = false;
        int mViewportWidth = 0;
        int mViewportHeight = 0;
    };
}

#endif
