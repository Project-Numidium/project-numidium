#ifndef NUMIDIUM_APPS_NUMIDIUM_MWWORLD_POSITIONCELLGRID_H
#define NUMIDIUM_APPS_NUMIDIUM_MWWORLD_POSITIONCELLGRID_H

#include <components/misc/vector.hpp>
#include <vector>


#include <components/esm/refid.hpp>

namespace MWWorld
{
    struct PositionCellGrid
    {
        Misc::Vec3f mPosition;
        Misc::Vec4i mCellBounds;
    };

    /// Positions closer than this share one preload.
    constexpr float terrainPreloadMergeDistance = 128.f;

    /// @return Primary and detached camera positions.
    std::vector<PositionCellGrid> terrainPreloadPositions(const Misc::Vec3f& primary, const Misc::Vec3f& playerPos,
        const Misc::Vec3f& cameraPos, bool cameraDetached, const Misc::Vec4i& grid, ESM::RefId worldspace);
}

#endif
