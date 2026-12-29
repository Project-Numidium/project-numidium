#include "gettilespositions.hpp"
#include <components/misc/vector.hpp>
#include <glm/mat4x4.hpp>

#include <components/misc/convert.hpp>

#include "settings.hpp"
#include "settingsutils.hpp"
#include "tilebounds.hpp"
#include "tileposition.hpp"



namespace DetourNavigator
{
    TilesPositionsRange makeTilesPositionsRange(
        const Misc::Vec2f& aabbMin, const Misc::Vec2f& aabbMax, const RecastSettings& settings)
    {
        Misc::Vec2f min = toNavMeshCoordinates(settings, aabbMin);
        Misc::Vec2f max = toNavMeshCoordinates(settings, aabbMax);

        const float border = getBorderSize(settings);
        min -= Misc::Vec2f(border, border);
        max += Misc::Vec2f(border, border);

        TilePosition minTile = getTilePosition(settings, min);
        TilePosition maxTile = getTilePosition(settings, max);

        if (minTile.x() > maxTile.x())
            std::swap(minTile.x(), maxTile.x());

        if (minTile.y() > maxTile.y())
            std::swap(minTile.y(), maxTile.y());

        return { minTile, maxTile + Misc::Vec2i(1, 1) };
    }

    TilesPositionsRange makeTilesPositionsRange(
        const Physics::NavigationShape& shape, const glm::dmat4& transform, const RecastSettings& settings)
    {
        const TileBounds bounds = makeObjectTileBounds(shape, transform);
        return makeTilesPositionsRange(bounds.mMin, bounds.mMax, settings);
    }

    TilesPositionsRange makeTilesPositionsRange(const Physics::NavigationShape& shape, const glm::dmat4& transform,
        const TileBounds& bounds, const RecastSettings& settings)
    {
        if (const auto intersection = getIntersection(bounds, makeObjectTileBounds(shape, transform)))
            return makeTilesPositionsRange(intersection->mMin, intersection->mMax, settings);
        return {};
    }

    TilesPositionsRange makeTilesPositionsRange(
        const int cellSize, const Misc::Vec3f& shift, const RecastSettings& settings)
    {
        const double halfSize = cellSize / 2;
        const Misc::Vec2f min(static_cast<float>(shift.x() - halfSize), static_cast<float>(shift.y() - halfSize));
        const Misc::Vec2f max(static_cast<float>(shift.x() + halfSize), static_cast<float>(shift.y() + halfSize));
        return makeTilesPositionsRange(min, max, settings);
    }

    TilesPositionsRange getIntersection(const TilesPositionsRange& a, const TilesPositionsRange& b) noexcept
    {
        const int beginX = std::max(a.mBegin.x(), b.mBegin.x());
        const int endX = std::min(a.mEnd.x(), b.mEnd.x());
        if (beginX > endX)
            return {};
        const int beginY = std::max(a.mBegin.y(), b.mBegin.y());
        const int endY = std::min(a.mEnd.y(), b.mEnd.y());
        if (beginY > endY)
            return {};
        return TilesPositionsRange{ TilePosition(beginX, beginY), TilePosition(endX, endY) };
    }

    TilesPositionsRange getUnion(const TilesPositionsRange& a, const TilesPositionsRange& b) noexcept
    {
        const int beginX = std::min(a.mBegin.x(), b.mBegin.x());
        const int endX = std::max(a.mEnd.x(), b.mEnd.x());
        const int beginY = std::min(a.mBegin.y(), b.mBegin.y());
        const int endY = std::max(a.mEnd.y(), b.mEnd.y());
        return TilesPositionsRange{ .mBegin = TilePosition(beginX, beginY), .mEnd = TilePosition(endX, endY) };
    }
}
