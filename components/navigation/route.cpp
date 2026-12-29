#include "route.hpp"
#include <components/misc/vector.hpp>

#include "pathgrid.hpp"

#include <components/misc/coordinateconverter.hpp>
#include <components/misc/math.hpp>
#include <components/misc/pathgridutils.hpp>

#include <algorithm>
#include <cassert>
#include <limits>

namespace
{
    // Chooses a reachable end pathgrid point.  start is assumed reachable.
    std::pair<size_t, bool> getClosestReachablePoint(
        const ESM::Pathgrid* grid, const Navigation::PathgridGraph* graph, const Misc::Vec3f& pos, size_t start)
    {
        assert(grid && !grid->mPoints.empty());

        float closestDistanceBetween = std::numeric_limits<float>::max();
        float closestDistanceReachable = std::numeric_limits<float>::max();
        size_t closestIndex = 0;
        size_t closestReachableIndex = 0;
        // TODO: if this full scan causes performance problems mapping pathgrid
        //       points to a quadtree may help
        for (size_t counter = 0; counter < grid->mPoints.size(); counter++)
        {
            float potentialDistBetween = Misc::distanceSquared(grid->mPoints[counter], pos);
            if (potentialDistBetween < closestDistanceReachable)
            {
                // found a closer one
                if (graph->isPointConnected(start, counter))
                {
                    closestDistanceReachable = potentialDistBetween;
                    closestReachableIndex = counter;
                }
                if (potentialDistBetween < closestDistanceBetween)
                {
                    closestDistanceBetween = potentialDistBetween;
                    closestIndex = counter;
                }
            }
        }

        // post-condition: start and endpoint must be connected
        assert(graph->isPointConnected(start, closestReachableIndex));

        // AiWander has logic that depends on whether a path was created, deleting
        // allowed nodes if not.  Hence a path needs to be created even if the start
        // and the end points are the same.

        return { closestReachableIndex, closestReachableIndex == closestIndex };
    }

    float sqrDistance(const Misc::Vec2f& lhs, const Misc::Vec2f& rhs)
    {
        return (lhs - rhs).length2();
    }

    float sqrDistanceIgnoreZ(const Misc::Vec3f& lhs, const Misc::Vec3f& rhs)
    {
        return sqrDistance(Misc::Vec2f(lhs.x(), lhs.y()), Misc::Vec2f(rhs.x(), rhs.y()));
    }

    // Returns true if turn in `p2` is less than 10 degrees and all the 3 points are almost on one line.
    bool isAlmostStraight(const Misc::Vec3f& p1, const Misc::Vec3f& p2, const Misc::Vec3f& p3, float pointTolerance)
    {
        Misc::Vec3f v1 = p1 - p2;
        Misc::Vec3f v3 = p3 - p2;
        v1.z() = v3.z() = 0;
        float dotProduct = v1.x() * v3.x() + v1.y() * v3.y();
        float crossProduct = v1.x() * v3.y() - v1.y() * v3.x();

        // Check that the angle between v1 and v3 is less or equal than 5 degrees.
        static const float cos175 = std::cos(std::numbers::pi_v<float> * (175.f / 180));
        bool checkAngle = dotProduct <= cos175 * v1.length() * v3.length();

        // Check that distance from p2 to the line (p1, p3) is less or equal than `pointTolerance`.
        bool checkDist = std::abs(crossProduct) <= pointTolerance * (p3 - p1).length();

        return checkAngle && checkDist;
    }
}

namespace Navigation
{
    /*
     * NOTE: This method may fail to find a path.  The caller must check the
     * result before using it.  If there is no path the AI routies need to
     * implement some other heuristics to reach the target.
     *
     * NOTE: It may be desirable to simply go directly to the endPoint if for
     *       example there are no pathgrids in this cell.
     *
     * NOTE: startPoint & endPoint are in world coordinates
     *
     * Updates mPath using aStarSearch() or ray test (if shortcut allowed).
     * mPath consists of pathgrid points, except the last element which is
     * endPoint.  This may be useful where the endPoint is not on a pathgrid
     * point (e.g. combat).  However, if the caller has already chosen a
     * pathgrid point (e.g. wander) then it may be worth while to call
     * pop_back() to remove the redundant entry.
     *
     * NOTE: coordinates must be converted prior to calling getClosestPoint()
     *
     *    |
     *    |       cell
     *    |     +-----------+
     *    |     |           |
     *    |     |           |
     *    |     |      @    |
     *    |  i  |   j       |
     *    |<--->|<---->|    |
     *    |     +-----------+
     *    |   k
     *    |<---------->|         world
     *    +-----------------------------
     *
     *    i = x value of cell itself (multiply by ESM::Land::REAL_SIZE to convert)
     *    j = @.x in local coordinates (i.e. within the cell)
     *    k = @.x in world coordinates
     */
    void buildPathgridRoute(const Misc::Vec3f& startPoint, const Misc::Vec3f& endPoint,
        const PathgridGraph& pathgridGraph, const Misc::CoordinateConverter& converter, const ClearPath& clear,
        std::back_insert_iterator<Route> out)
    {
        const auto pathgrid = pathgridGraph.getPathgrid();

        // Refer to AiWander research topic on numidium forums for some background.
        // Maybe there is no pathgrid for this cell.  Just go to destination and let
        // physics take care of any blockages.
        if (!pathgrid || pathgrid->mPoints.empty())
            return;

        // NOTE: getClosestPoint expects local coordinates

        // NOTE: It is possible that getClosestPoint returns a pathgrind point index
        //       that is unreachable in some situations. e.g. actor is standing
        //       outside an area enclosed by walls, but there is a pathgrid
        //       point right behind the wall that is closer than any pathgrid
        //       point outside the wall
        Misc::Vec3f startPointInLocalCoords(converter.toLocalVec3(startPoint));
        const size_t startNode = Misc::getClosestPoint(*pathgrid, startPointInLocalCoords);

        Misc::Vec3f endPointInLocalCoords(converter.toLocalVec3(endPoint));
        std::pair<size_t, bool> endNode
            = getClosestReachablePoint(pathgrid, &pathgridGraph, endPointInLocalCoords, startNode);

        // if it's shorter for actor to travel from start to end, than to travel from either
        // start or end to nearest pathgrid point, just travel from start to end.
        float startToEndLength2 = (endPointInLocalCoords - startPointInLocalCoords).length2();
        float endTolastNodeLength2 = Misc::distanceSquared(pathgrid->mPoints[endNode.first], endPointInLocalCoords);
        float startTo1stNodeLength2 = Misc::distanceSquared(pathgrid->mPoints[startNode], startPointInLocalCoords);
        if ((startToEndLength2 < startTo1stNodeLength2) || (startToEndLength2 < endTolastNodeLength2))
        {
            *out++ = endPoint;
            return;
        }

        // AiWander has logic that depends on whether a path was created,
        // deleting allowed nodes if not.  Hence a path needs to be created
        // even if the start and the end points are the same.
        // NOTE: aStarSearch will return an empty path if the start and end
        //       nodes are the same
        if (startNode == endNode.first)
        {
            ESM::Pathgrid::Point temp(pathgrid->mPoints[startNode]);
            converter.toWorld(temp);
            *out++ = Misc::Convert::makeVec3f(temp);
        }
        else
        {
            auto path = pathgridGraph.aStarSearch(startNode, endNode.first);

            // If nearest path node is in opposite direction from second, remove it from path.
            // Especially useful for wandering actors, if the nearest node is blocked for some reason.
            if (path.size() > 1)
            {
                ESM::Pathgrid::Point secondNode = *(++path.begin());
                Misc::Vec3f firstNodeVec3f = Misc::Convert::makeVec3f(pathgrid->mPoints[startNode]);
                Misc::Vec3f secondNodeVec3f = Misc::Convert::makeVec3f(secondNode);
                Misc::Vec3f toSecondNodeVec3f = secondNodeVec3f - firstNodeVec3f;
                Misc::Vec3f toStartPointVec3f = startPointInLocalCoords - firstNodeVec3f;
                if (toSecondNodeVec3f * toStartPointVec3f > 0)
                {
                    ESM::Pathgrid::Point temp(secondNode);
                    converter.toWorld(temp);
                    // Add Z offset since path node can overlap with other objects.
                    const Misc::Vec3f zOffset(0.f, 0.f, 16.f);
                    const Misc::Vec3f from = startPoint + zOffset;
                    const Misc::Vec3f to = Misc::Convert::makeVec3f(temp) + zOffset;
                    if (clear(from, to))
                        path.pop_front();
                }
            }

            // convert supplied path to world coordinates
            std::transform(path.begin(), path.end(), out, [&](ESM::Pathgrid::Point& point) {
                converter.toWorld(point);
                return Misc::Convert::makeVec3f(point);
            });
        }

        // If endNode found is NOT the closest PathGrid point to the endPoint,
        // assume endPoint is not reachable from endNode. In which case,
        // path ends at endNode.
        //
        // So only add the destination (which may be different to the closest
        // pathgrid point) when endNode was the closest point to endPoint.
        //
        // This logic can fail in the opposite situate, e.g. endPoint may
        // have been reachable but happened to be very close to an
        // unreachable pathgrid point.
        //
        // The AI routines will have to deal with such situations.
        if (endNode.second)
            *out++ = endPoint;
    }

    void updateRoute(Route& path, const Misc::Vec3f& position, float pointTolerance, float destinationTolerance,
        UpdateOptions options, const ClearPath& isValidShortcut)
    {
        if (path.empty())
            return;

        while (path.size() > 1 && sqrDistanceIgnoreZ(path.front(), position) < pointTolerance * pointTolerance)
            path.pop_front();

        if (options.mShorten)
        {
            while (path.size() > 2 && isAlmostStraight(path[0], path[1], path[2], pointTolerance)
                && isValidShortcut(path[0], path[2]))
                path.erase(path.begin() + 1);
            if (path.size() > 1 && isAlmostStraight(position, path[0], path[1], pointTolerance)
                && isValidShortcut(position, path[1]))
                path.pop_front();
        }

        if (options.mRemoveLoops && path.size() > 1)
        {
            std::size_t begin = 0;
            for (std::size_t i = 1; i < path.size(); ++i)
            {
                const float sqrDistance = Misc::getVectorToLine(position, path[i - 1], path[i]).length2();
                if (sqrDistance < pointTolerance * pointTolerance && isValidShortcut(position, path[i]))
                    begin = i;
            }
            for (std::size_t i = 0; i < begin; ++i)
                path.pop_front();
        }

        if (path.size() == 1)
        {
            float distSqr;
            if (options.mCanMoveByZ)
                distSqr = (path.front() - position).length2();
            else
                distSqr = sqrDistanceIgnoreZ(path.front(), position);
            if (distSqr < destinationTolerance * destinationTolerance)
                path.pop_front();
        }
    }
}
