#pragma once

struct lua_State;

namespace LuaV2
{
    class WorldBindings;
    void installCrimeRules(lua_State* lua, WorldBindings& view);
}
