#pragma once

#include "world.hpp"

struct lua_State;

namespace LuaV2
{
    class Runtime;
    class WorldBindings;

    void registerItemService(Runtime& runtime, WorldBindings& view);
    void readItemProperties(lua_State* lua, int index, WorldBindings& view, ItemStack& stack, Attributes& attributes);
    void updateItem(World& world, const ObjectPtr& item, ObjectState state);
}
