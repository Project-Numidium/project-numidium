#pragma once
namespace LuaV2
{
    class Runtime;
    class WorldBindings;
    void registerInventoryService(Runtime& runtime, WorldBindings& view);
}
