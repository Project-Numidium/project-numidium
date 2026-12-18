#pragma once

namespace LuaV2
{
    class Runtime;
    class WorldBindings;
    enum class Role;

    void registerSimulation(Runtime& runtime, WorldBindings& view, Role role, bool privateWorld);
}
