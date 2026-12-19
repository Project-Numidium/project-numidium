#include "menuscripts.hpp"

#include "nativefunction.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/statemanager.hpp"

#include "context.hpp"
#include "luamanagerimp.hpp"

namespace MWLua
{
    namespace
    {
        bool shouldBypass(const std::optional<Native::Table>& options)
        {
            if (options.has_value())
                return options->get_or("bypass", false);

            return false;
        }
    }

    void pushMenuPackage(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        lua_newtable(lua);

        Native::constants(lua, "STATE",
            {
                { "NoGame", static_cast<int>(MWBase::StateManager::State_NoGame) },
                { "Running", static_cast<int>(MWBase::StateManager::State_Running) },
                { "Ended", static_cast<int>(MWBase::StateManager::State_Ended) },
            });

        Native::bind(lua, "getState", []() -> int { return MWBase::Environment::get().getStateManager()->getState(); });

        Native::bind(lua, "newGame", [](const std::optional<Native::Table>& options) {
            MWBase::Environment::get().getStateManager()->requestNewGame(shouldBypass(options));
        });

        Native::bind(lua, "quit", []() { MWBase::Environment::get().getStateManager()->requestQuit(); });
        LuaUtil::wrapReadOnly(lua);
    }
}
