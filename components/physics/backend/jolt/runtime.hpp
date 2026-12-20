#ifndef NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_RUNTIME_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_RUNTIME_HPP

#include <components/resource/collisionshape.hpp>

namespace Physics::Jolt
{
    // Called by the dedicated opt-in entry points before any scene or worker starts.
    void enableWorldQueries();

    Bounds shapeBounds(const Resource::CollisionShape& source);
    std::optional<Hit> traceActor(const Query& query, const Occupant& actor);
}
#endif
