#ifndef NUMIDIUM_COMPONENTS_LUAV2_PHYSICSSERVICE_HPP
#define NUMIDIUM_COMPONENTS_LUAV2_PHYSICSSERVICE_HPP

#include "world.hpp"

struct lua_State;

namespace LuaV2
{
    class Runtime;
    class WorldBindings;
    enum class Role;

    void registerPhysicsService(Runtime& runtime, Role role, WorldBindings& view);
    void pushPhysicsService(lua_State* lua, Physics::Cast& cast, WorldBindings* view, ClientRaycast* client = nullptr,
        std::string_view cell = {});
    Physics::Query readRay(lua_State* lua);
    int pushRaycastResult(lua_State* lua, const Physics::Query& query, const std::optional<Physics::Hit>& hit,
        WorldBindings* view, std::string_view objectId = {});
}
#endif
