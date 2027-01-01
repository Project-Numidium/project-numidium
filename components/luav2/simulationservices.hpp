#pragma once

#include <optional>

struct lua_State;

namespace LuaV2
{
    struct ReferenceSnapshot;
    void pushReference(lua_State* lua, const std::optional<ReferenceSnapshot>& reference);

    class Runtime;
    class WorldBindings;
    class RuntimeSignal;

    void registerSimulationServices(Runtime& runtime, WorldBindings& view, RuntimeSignal& marker);
}
