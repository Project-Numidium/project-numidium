#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_GETTILESPOSITIONS_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_GETTILESPOSITIONS_H

#include "tilebounds.hpp"
#include "tileposition.hpp"
#include "tilespositionsrange.hpp"
#include <components/misc/vector.hpp>
#include <glm/mat4x4.hpp>

namespace DetourNavigator
{
    struct RecastSettings;

    TilesPositionsRange makeTilesPositionsRange(
        const Misc::Vec2f& aabbMin, const Misc::Vec2f& aabbMax, const RecastSettings& settings);

    TilesPositionsRange makeTilesPositionsRange(
        const Physics::NavigationShape& shape, const glm::dmat4& transform, const RecastSettings& settings);

    TilesPositionsRange makeTilesPositionsRange(const Physics::NavigationShape& shape, const glm::dmat4& transform,
        const TileBounds& bounds, const RecastSettings& settings);

    TilesPositionsRange makeTilesPositionsRange(
        const int cellSize, const Misc::Vec3f& shift, const RecastSettings& settings);

    template <class Callback>
    inline void getTilesPositions(const TilesPositionsRange& range, Callback&& callback)
    {
        for (int tileX = range.mBegin.x(); tileX < range.mEnd.x(); ++tileX)
            for (int tileY = range.mBegin.y(); tileY < range.mEnd.y(); ++tileY)
                callback(TilePosition{ tileX, tileY });
    }

    inline bool isInTilesPositionsRange(int begin, int end, int coordinate)
    {
        return begin <= coordinate && coordinate < end;
    }

    inline bool isInTilesPositionsRange(const TilesPositionsRange& range, const TilePosition& position)
    {
        return isInTilesPositionsRange(range.mBegin.x(), range.mEnd.x(), position.x())
            && isInTilesPositionsRange(range.mBegin.y(), range.mEnd.y(), position.y());
    }

    TilesPositionsRange getIntersection(const TilesPositionsRange& a, const TilesPositionsRange& b) noexcept;

    TilesPositionsRange getUnion(const TilesPositionsRange& a, const TilesPositionsRange& b) noexcept;
}

#endif
