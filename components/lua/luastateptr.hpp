#ifndef NUMIDIUM_COMPONENTS_LUA_LUASTATEPTR_H
#define NUMIDIUM_COMPONENTS_LUA_LUASTATEPTR_H

#include "binding.hpp"

#include <memory>

namespace LuaUtil
{
    struct CloseLuaState
    {
        void operator()(lua_State* state) noexcept { lua_close(state); }
    };

    using LuaStatePtr = std::unique_ptr<lua_State, CloseLuaState>;
}

#endif
