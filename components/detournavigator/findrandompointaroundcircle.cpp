#include "findrandompointaroundcircle.hpp"
#include <components/misc/vector.hpp>

#include <DetourNavMesh.h>
#include <DetourNavMeshQuery.h>

namespace DetourNavigator
{
    std::optional<Misc::Vec3f> findRandomPointAroundCircle(const dtNavMeshQuery& navMeshQuery,
        const Misc::Vec3f& halfExtents, const Misc::Vec3f& start, const float maxRadius, const Flags includeFlags,
        float (*prng)())
    {
        dtQueryFilter queryFilter;
        queryFilter.setIncludeFlags(includeFlags);

        dtPolyRef startRef = 0;
        const dtStatus status
            = navMeshQuery.findNearestPoly(start.ptr(), halfExtents.ptr(), &queryFilter, &startRef, nullptr);
        if (dtStatusFailed(status))
            return std::nullopt;

        dtPolyRef resultRef = 0;
        Misc::Vec3f resultPosition;

        navMeshQuery.findRandomPointAroundCircle(
            startRef, start.ptr(), maxRadius, &queryFilter, prng, &resultRef, resultPosition.ptr());

        if (resultRef == 0)
            return std::optional<Misc::Vec3f>();

        return std::optional<Misc::Vec3f>(resultPosition);
    }
}
