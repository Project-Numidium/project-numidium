#pragma once

#include "replication.hpp"

struct lua_State;

namespace LuaV2
{
    class Runtime;
    class WorldBindings;

    void registerReplication(Runtime& runtime, WorldBindings& view);
    void pushReplicationScopes(lua_State* lua);
    ReplicationScope readScope(lua_State* lua, int index);
}
