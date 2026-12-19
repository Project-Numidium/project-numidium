#ifndef NUMIDIUM_COMPONENTS_LUAV2_PHYSICSSERVICE_HPP
#define NUMIDIUM_COMPONENTS_LUAV2_PHYSICSSERVICE_HPP

#include "world.hpp"

struct lua_State;

namespace LuaV2
{
    class Runtime;
    enum class Role;

    void registerPhysicsService(Runtime& runtime, Role role, World& world);
    void pushPhysicsService(lua_State* lua, Physics::Cast& cast);
}
#endif
