#ifndef NUMIDIUM_COMPONENTS_LUAV2_CALL_H
#define NUMIDIUM_COMPONENTS_LUAV2_CALL_H

#include <components/lua/binding.hpp>

namespace LuaV2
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
            int mPrevious;
            ~Reset() { mCountdown = mPrevious; }
        } reset{ countdown, countdown };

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
