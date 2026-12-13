#ifndef OPENMW_NETWORK_SCRIPTING_CALL_H
#define OPENMW_NETWORK_SCRIPTING_CALL_H

#include <components/lua/binding.hpp>

namespace Network::Scripting
{
    // A require inside an entry point or event shares the caller's budget.
    template <class Function>
    void runProtected(lua_State* lua, Function function)
    {
        LuaUtil::Binding::StackGuard stack(lua);
        auto& countdown = lua_callbacks(lua)->instructionCountdown;
        struct Reset
        {
            int& mCountdown;
            ~Reset() { mCountdown = 0; }
        } reset{ countdown };

        LuaUtil::Binding::protectedCall(
            lua,
            [](lua_State* state, void* data) {
                lua_callbacks(state)->instructionCountdown = 1000000;
                (*static_cast<Function*>(data))(state);
            },
            &function);
    }
}

#endif
