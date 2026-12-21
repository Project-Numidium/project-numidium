#ifndef NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_RUNTIME_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_RUNTIME_HPP

#include <components/physics/worldqueries.hpp>
#include <string>

namespace Physics::Jolt
{
    std::string queryProfile();
    std::unique_ptr<WorldQueries> createWorldQueries(const char* owner);

    Bounds shapeBounds(const Resource::CollisionShape& source);
    std::optional<Hit> traceActor(const Query& query, const Occupant& actor);
}
#endif
