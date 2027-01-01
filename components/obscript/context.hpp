#pragma once

#include <components/lua/binding.hpp>

namespace OBScript
{
    // The trusted world context occupies slot 1. VM-owned storage keeps all
    // references tied to the lifetime of the simulation.
    inline int field(lua_State* lua, int object, const char* name)
    {
        lua_getfield(lua, object, name);
        return lua_gettop(lua);
    }

    inline void method(lua_State* lua, int object, const char* name)
    {
        lua_getfield(lua, object, name);
        lua_pushvalue(lua, object);
    }

    inline std::string textField(lua_State* lua, int object, const char* name)
    {
        LuaUtil::Binding::StackGuard guard(lua);
        lua_getfield(lua, object, name);
        const char* value = lua_tostring(lua, -1);
        return value ? value : "";
    }

    int attach(lua_State* lua);
    int dispatch(lua_State* lua);
    int step(lua_State* lua);
    int readLocal(lua_State* lua);
    int writeLocal(lua_State* lua);
    int warn(lua_State* lua);
    int command(lua_State* lua);
    void reportMissingCommand(lua_State* lua, unsigned op, int count);
    void loadPrograms(lua_State* lua, int record);
    void report(lua_State* lua, std::string_view message, int source = 0);
    const char* eventName(int code);
}
