#pragma once

struct lua_State;

namespace LuaV2
{
    class Runtime;
    class WorldBindings;
    void registerEquipmentService(Runtime& runtime, WorldBindings& view);
    void installCoverage(lua_State* lua, WorldBindings& view, int index);
}
