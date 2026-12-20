#ifndef NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_RUNTIME_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_RUNTIME_HPP

namespace Physics::Jolt
{
    // Called by the dedicated opt-in entry points before any scene or worker starts.
    void enableStaticQueries();
}
#endif
