#pragma once

#include "world.hpp"

struct lua_State;

namespace LuaV2
{
    class WorldBindings;

    void registerActorStats(lua_State* lua);
    std::shared_ptr<const StatSheet> actorStats(World& world, const ObjectPtr& actor);
    void setBaseStat(World& world, const ObjectPtr& actor, const std::string& name, double value);
}
