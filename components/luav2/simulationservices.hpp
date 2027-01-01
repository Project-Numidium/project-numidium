#pragma once

namespace LuaV2
{
    class Runtime;
    class WorldBindings;
    class RuntimeSignal;

    void registerSimulationServices(Runtime& runtime, WorldBindings& view, RuntimeSignal& marker);
}
