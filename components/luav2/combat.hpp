#pragma once

#include "worldbindings.hpp"

namespace LuaV2
{
    void pushActorOperations(lua_State* lua, WorldBindings& view);
    LuaUtil::Binding::RegistryRef registerCombat(Runtime& runtime, WorldBindings& view, Role role,
        const LuaUtil::Binding::RegistryRef& simulation, const LuaUtil::Binding::RegistryRef& native,
        const LuaUtil::Binding::RegistryRef& projectiles);
    void stepCombat(WorldBindings& view, double seconds);
}
