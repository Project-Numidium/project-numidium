#include "menuservice.hpp"

#include "../../bindingcontext.hpp"

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/soundmanager.hpp"
#include "../../../mwgui/windowmanagerimp.hpp"
#include <components/fallback/fallback.hpp>
#include <components/vfs/manager.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    using Screen = UiRuntime::Screen;

    namespace
    {
        int claimTitle(lua_State* state);
        int releaseTitle(lua_State* state);
        int isTitleVisible(lua_State* state);
        int getFallback(lua_State* state);
        int newGame(lua_State*);
        int isGameRunning(lua_State* state);
        int hasSaves(lua_State* state);
        int getVersion(lua_State* state);
        int isMainMenuVisible(lua_State* state);
        int setMenuOverlayOpen(lua_State* state);
        int quit(lua_State*);
        int playMusic(lua_State* state);
        int stopMusic(lua_State*);
        int isMusicPlaying(lua_State* state);
    }

    void registerMenuService(lua_State* lua, const std::shared_ptr<Screen>& screen)
    {
        lua_newtable(lua);
        pushUserdata(lua, screenType, screen);
        setFunction<claimTitle>(lua, "ClaimTitle", 1);
        pushUserdata(lua, screenType, screen);
        setFunction<releaseTitle>(lua, "ReleaseTitle", 1);
        setFunction<isTitleVisible>(lua, "IsTitleVisible");
        setFunction<getFallback>(lua, "GetFallback");
        setFunction<newGame>(lua, "NewGame");
        setFunction<isGameRunning>(lua, "IsGameRunning");
        setFunction<hasSaves>(lua, "HasSaves");
        setFunction<getVersion>(lua, "GetVersion");
        setFunction<isMainMenuVisible>(lua, "IsMainMenuVisible");
        auto& context = getBindingContext(*screen);
        context.mOptionsRequested = std::make_shared<Signal>();
        pushUserdata(lua, signalType, SignalHandle{ screen, context.mOptionsRequested });
        lua_setfield(lua, -2, "OptionsRequested");
        context.mLoadRequested = std::make_shared<Signal>();
        pushUserdata(lua, signalType, SignalHandle{ screen, context.mLoadRequested });
        lua_setfield(lua, -2, "LoadRequested");
        context.mSaveRequested = std::make_shared<Signal>();
        pushUserdata(lua, signalType, SignalHandle{ screen, context.mSaveRequested });
        lua_setfield(lua, -2, "SaveRequested");
        pushUserdata(lua, screenType, screen);
        setFunction<setMenuOverlayOpen>(lua, "SetMenuOverlayOpen", 1);
        lua_getfield(lua, -1, "SetMenuOverlayOpen");
        lua_setfield(lua, -2, "SetOptionsOpen");
        setFunction<quit>(lua, "Quit");
        setFunction<playMusic>(lua, "PlayMusic");
        setFunction<stopMusic>(lua, "StopMusic");
        setFunction<isMusicPlaying>(lua, "IsMusicPlaying");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "MenuService");
    }

    namespace
    {
        MWGui::WindowManager& titleWindows()
        {
            return static_cast<MWGui::WindowManager&>(*MWBase::Environment::get().getWindowManager());
        }

        int claimTitle(lua_State* state)
        {
            auto& screen = *handle<std::shared_ptr<Screen>>(state, lua_upvalueindex(1), screenType);
            if (!UiRuntime::claimTitle(screen))
                return 0;
            lua_pushboolean(state, true);
            return 1;
        }

        int releaseTitle(lua_State* state)
        {
            UiRuntime::releaseTitle(*handle<std::shared_ptr<Screen>>(state, lua_upvalueindex(1), screenType));
            return 0;
        }

        int isTitleVisible(lua_State* state)
        {
            const bool title
                = MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_NoGame;
            lua_pushboolean(state, title && titleWindows().containsMode(MWGui::GM_MainMenu));
            return 1;
        }

        int getFallback(lua_State* state)
        {
            pushString(state, Fallback::Map::getString(checkString(state, 1)));
            return 1;
        }

        int newGame(lua_State*)
        {
            MWBase::Environment::get().getStateManager()->requestNewGame(false);
            return 0;
        }

        int isGameRunning(lua_State* state)
        {
            lua_pushboolean(
                state, MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_Running);
            return 1;
        }

        int hasSaves(lua_State* state)
        {
            auto& game = *MWBase::Environment::get().getStateManager();
            lua_pushboolean(state, game.characterBegin() != game.characterEnd());
            return 1;
        }

        int getVersion(lua_State* state)
        {
            pushString(state, titleWindows().getVersionDescription());
            return 1;
        }

        int isMainMenuVisible(lua_State* state)
        {
            lua_pushboolean(state, titleWindows().getMode() == MWGui::GM_MainMenu);
            return 1;
        }

        int setMenuOverlayOpen(lua_State* state)
        {
            getBindingContext(*handle<std::shared_ptr<Screen>>(state, lua_upvalueindex(1), screenType)).mMenuOverlayOpen
                = checkBoolean(state, 1);
            return 0;
        }

        int quit(lua_State*)
        {
            MWBase::Environment::get().getStateManager()->requestQuit();
            return 0;
        }

        int playMusic(lua_State* state)
        {
            const VFS::Path::Normalized path(checkString(state, 1));
            MWBase::Environment::get().getSoundManager()->streamMusic(path, MWSound::MusicType::Normal);
            return 0;
        }

        int stopMusic(lua_State*)
        {
            MWBase::Environment::get().getSoundManager()->stopMusic();
            return 0;
        }

        int isMusicPlaying(lua_State* state)
        {
            lua_pushboolean(state, MWBase::Environment::get().getSoundManager()->isMusicPlaying());
            return 1;
        }
    }
}
