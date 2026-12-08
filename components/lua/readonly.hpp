#ifndef COMPONENTS_LUA_READONLY_H
#define COMPONENTS_LUA_READONLY_H

struct lua_State;

namespace LuaUtil
{
    // Replace the table on top of the stack with its read-only userdata proxy.
    void wrapReadOnly(lua_State* lua, bool strictIndex = false);
}

#endif
