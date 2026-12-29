#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_RAYCAST_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_RAYCAST_H

#include "flags.hpp"
#include <components/misc/vector.hpp>

#include <optional>

class dtNavMeshQuery;

namespace DetourNavigator
{
    struct DetourSettings;

    std::optional<Misc::Vec3f> raycast(const dtNavMeshQuery& navMeshQuery, const Misc::Vec3f& halfExtents,
        const Misc::Vec3f& start, const Misc::Vec3f& end, const Flags includeFlags);
}

#endif
