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

    namespace
    {
        int getFallback(lua_State* state);
        int newGame(lua_State*);
        int returnToTitle(lua_State*);
        int isGameRunning(lua_State* state);
        int hasSaves(lua_State* state);
        int getVersion(lua_State* state);
        int quit(lua_State*);
        int playMusic(lua_State* state);
        int stopMusic(lua_State*);
        int isMusicPlaying(lua_State* state);
    }

    void registerMenuService(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<getFallback>(lua, "GetFallback");
        setFunction<newGame>(lua, "NewGame");
        setFunction<returnToTitle>(lua, "ReturnToTitle");
        setFunction<isGameRunning>(lua, "IsGameRunning");
        setFunction<hasSaves>(lua, "HasSaves");
        setFunction<getVersion>(lua, "GetVersion");
        setFunction<quit>(lua, "Quit");
        setFunction<playMusic>(lua, "PlayMusic");
        setFunction<stopMusic>(lua, "StopMusic");
        setFunction<isMusicPlaying>(lua, "IsMusicPlaying");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "MenuService");
    }

    namespace
    {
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

        int returnToTitle(lua_State*)
        {
            MWBase::Environment::get().getStateManager()->requestReturnToTitle();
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
            pushString(state, MWBase::Environment::get().getWindowManager()->getVersionDescription());
            return 1;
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
