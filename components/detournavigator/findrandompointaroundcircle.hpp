#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_FINDRANDOMPOINTAROUNDCIRCLE_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_FINDRANDOMPOINTAROUNDCIRCLE_H

#include "flags.hpp"
#include <components/misc/vector.hpp>

#include <optional>

class dtNavMeshQuery;

namespace DetourNavigator
{
    struct DetourSettings;

    std::optional<Misc::Vec3f> findRandomPointAroundCircle(const dtNavMeshQuery& navMeshQuery,
        const Misc::Vec3f& halfExtents, const Misc::Vec3f& start, const float maxRadius, const Flags includeFlags,
        float (*prng)());
}

#endif
