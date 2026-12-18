#pragma once

struct lua_State;

namespace LuaV2
{
    class WorldBindings;
    void registerCrafting(lua_State* lua, WorldBindings& bindings);
}
