#include "runservice.hpp"

#include "../../bindingcontext.hpp"
#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/statemanager.hpp"
#include <components/luav2/signal.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int finishPlayerDeath(lua_State*)
        {
            auto& state = *MWBase::Environment::get().getStateManager();
            if (state.getState() == MWBase::StateManager::State_Running)
            {
                state.endGame();
                state.playerDeathAnimationFinished();
            }
            return 0;
        }

        int getGameState(lua_State* lua)
        {
            const auto state = MWBase::Environment::get().getStateManager()->getState();
            switch (state)
            {
                case MWBase::StateManager::State_NoGame:
                    lua_pushliteral(lua, "NoGame");
                    break;
                case MWBase::StateManager::State_Running:
                    lua_pushliteral(lua, "Running");
                    break;
                case MWBase::StateManager::State_Ended:
                    lua_pushliteral(lua, "Ended");
                    break;
            }
            return 1;
        }
    }

    void registerEvents(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        auto& context = getBindingContext(*screen);
        lua_newtable(lua);
        pushUserdata(lua, signalType, SignalHandle{ screen, context.mPreRender });
        lua_setfield(lua, -2, "OnFrame");
        if (context.mApplication)
        {
            pushUserdata(lua, signalType, SignalHandle{ screen, context.mStateChanged });
            lua_setfield(lua, -2, "OnStateChanged");
        }
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "Events");
    }

    void registerRunService(lua_State* lua, int numidium, RuntimeSignal& stopping,
        const std::shared_ptr<UiRuntime::Screen>& screen, bool multiplayer)
    {
        lua_newtable(lua);
        lua_pushliteral(lua, "Client");
        lua_setfield(lua, -2, "Role");
        auto& context = getBindingContext(*screen);
        if (context.mApplication)
        {
            const auto addSignal = [&](const char* name, std::shared_ptr<Signal>& signal) {
                signal = std::make_shared<Signal>();
                pushUserdata(lua, signalType, SignalHandle{ screen, signal });
                lua_setfield(lua, -2, name);
            };
            setFunction<getGameState>(lua, "GetGameState");
            pushUserdata(lua, signalType, SignalHandle{ screen, context.mStateChanged });
            lua_setfield(lua, -2, "GameStateChanged");
            addSignal("PlayerDeathAnimationFinished", context.mPlayerDeathFinished);
            addSignal("ContentLoaded", context.mContentLoaded);
            addSignal("EngineReady", context.mEngineReady);
            addSignal("WorldEntered", context.mWorldEntered);
            addSignal("WorldLeft", context.mWorldLeft);
        }
        else
        {
            lua_pushboolean(lua, !multiplayer);
            lua_setfield(lua, -2, "IsPrivate");
            if (!multiplayer)
                setFunction<finishPlayerDeath>(lua, "FinishPlayerDeath");
        }
        stopping.push(lua);
        lua_setfield(lua, -2, "Stopping");
        lua_getfield(lua, numidium, "Events");
        lua_getfield(lua, -1, "OnFrame");
        lua_remove(lua, -2);
        lua_setfield(lua, -2, "PreRender");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "RunService");
    }
}
