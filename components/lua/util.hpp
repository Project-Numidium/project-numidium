#ifndef COMPONENTS_LUA_UTIL_H
#define COMPONENTS_LUA_UTIL_H

#include <chrono>
#include <cstdint>

#include <components/esm/refid.hpp>

namespace LuaUtil
{
    void pushRefId(lua_State* lua, const ESM::RefId& id);

    inline double getRealTime()
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // Lua arrays index from 1
    constexpr inline std::int64_t fromLuaIndex(std::int64_t i)
    {
        return i - 1;
    }

    constexpr inline std::int64_t toLuaIndex(std::int64_t i)
    {
        return i + 1;
    }
}

#endif
