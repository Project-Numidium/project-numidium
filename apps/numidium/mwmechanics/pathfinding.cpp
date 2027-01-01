#include "pathfinding.hpp"
#include <components/misc/vector.hpp>

#include <iterator>
#include <limits>


#include <components/debug/debuglog.hpp>
#include <components/detournavigator/debug.hpp>
#include <components/detournavigator/navigatorutils.hpp>
#include <components/misc/coordinateconverter.hpp>
#include <components/navigation/route.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"

#include "../mwphysics/raycasting.hpp"

#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"

#include "actorutil.hpp"
#include <components/navigation/pathgrid.hpp>

namespace
{
    float getHeight(const MWWorld::ConstPtr& actor)
    {
        const auto world = MWBase::Environment::get().getWorld();
        const auto halfExtents = world->getHalfExtents(actor);
        return 2.f * halfExtents.z();
    }

    struct IsValidShortcut
    {
        const DetourNavigator::Navigator* mNavigator;
        const DetourNavigator::AgentBounds mAgentBounds;
        const DetourNavigator::Flags mFlags;

        bool operator()(const Misc::Vec3f& start, const Misc::Vec3f& end) const
        {
            const auto position = DetourNavigator::raycast(*mNavigator, mAgentBounds, start, end, mFlags);
            return position.has_value()
                && std::abs((position.value() - start).length2() - (end - start).length2()) <= 1;
        }
    };
}

namespace MWMechanics
{
    float getPathDistance(const MWWorld::Ptr& actor, const Misc::Vec3f& lhs, const Misc::Vec3f& rhs)
    {
        if (std::abs(lhs.z() - rhs.z()) > getHeight(actor) || canActorMoveByZAxis(actor))
            return distance(lhs, rhs);
        return distanceIgnoreZ(lhs, rhs);
    }

    bool checkWayIsClear(const Misc::Vec3f& from, const Misc::Vec3f& to, float offsetXY)
    {
        Misc::Vec3f dir = to - from;
        dir.z() = 0;
        dir.normalize();
        float verticalOffset = 200; // instead of '200' here we want the height of the actor
        const Misc::Vec3f adjustedFrom = from + dir * offsetXY + Misc::Z_AXIS * verticalOffset;

        // cast up-down ray and find height of hit in world space
        float h = adjustedFrom.z()
            - MWBase::Environment::get().getWorld()->getDistToNearestRayHit(
                adjustedFrom, -Misc::Z_AXIS, verticalOffset + PATHFIND_Z_REACH + 1);

        return (std::abs(from.z() - h) <= PATHFIND_Z_REACH);
    }

    void PathFinder::buildPathByPathgridImpl(const Misc::Vec3f& startPoint, const Misc::Vec3f& endPoint,
        const PathgridGraph& pathgridGraph, std::back_insert_iterator<std::deque<Misc::Vec3f>> out)
    {
        Navigation::buildPathgridRoute(
            startPoint, endPoint, pathgridGraph, Misc::makeCoordinateConverter(*mCell->getCell()).toWorldVec3({}),
            [](const Misc::Vec3f& from, const Misc::Vec3f& to) {
                return !MWBase::Environment::get()
                            .getWorld()
                            ->getRayCasting()
                            ->castRay(from, to, MWPhysics::CollisionType_World)
                            .mHit;
            },
            out);
    }

    float PathFinder::getZAngleToNext(float x, float y) const
    {
        // This should never happen (programmers should have an if statement checking
        // isPathConstructed that prevents this call if otherwise).
        if (mPath.empty())
            return 0.;

        const auto& nextPoint = mPath.front();
        const float directionX = nextPoint.x() - x;
        const float directionY = nextPoint.y() - y;

        return std::atan2(directionX, directionY);
    }

    float PathFinder::getXAngleToNext(float x, float y, float z) const
    {
        // This should never happen (programmers should have an if statement checking
        // isPathConstructed that prevents this call if otherwise).
        if (mPath.empty())
            return 0.;

        const Misc::Vec3f dir = mPath.front() - Misc::Vec3f(x, y, z);

        return getXAngleToDir(dir);
    }

    void PathFinder::update(const Misc::Vec3f& position, float pointTolerance, float destinationTolerance,
        UpdateFlags updateFlags, const DetourNavigator::AgentBounds& agentBounds, DetourNavigator::Flags pathFlags)
    {
        if (mPath.empty())
            return;

        const IsValidShortcut shortcut{ MWBase::Environment::get().getWorld()->getNavigator(), agentBounds, pathFlags };
        Navigation::updateRoute(mPath, position, pointTolerance, destinationTolerance,
            { (updateFlags & UpdateFlag_CanMoveByZ) != 0, (updateFlags & UpdateFlag_ShortenIfAlmostStraight) != 0,
                (updateFlags & UpdateFlag_RemoveLoops) != 0 },
            shortcut);
    }

    void PathFinder::buildStraightPath(const Misc::Vec3f& endPoint)
    {
        mPath.clear();
        mPath.push_back(endPoint);
        mConstructed = true;
    }

    void PathFinder::buildPathByNavMesh(const MWWorld::ConstPtr& actor, const Misc::Vec3f& startPoint,
        const Misc::Vec3f& endPoint, const DetourNavigator::AgentBounds& agentBounds,
        const DetourNavigator::Flags flags, const DetourNavigator::AreaCosts& areaCosts, float endTolerance,
        PathType pathType, std::span<const Misc::Vec3f> checkpoints)
    {
        mPath.clear();

        // If it's not possible to build path over navmesh due to disabled navmesh generation fallback to straight path
        DetourNavigator::Status status = buildPathByNavigatorImpl(actor, startPoint, endPoint, agentBounds, flags,
            areaCosts, endTolerance, pathType, checkpoints, std::back_inserter(mPath));

        if (status != DetourNavigator::Status::Success)
            mPath.clear();

        if (status == DetourNavigator::Status::NavMeshNotFound)
            mPath.push_back(endPoint);

        mConstructed = !mPath.empty();
    }

    void PathFinder::buildPath(const MWWorld::ConstPtr& actor, const Misc::Vec3f& startPoint,
        const Misc::Vec3f& endPoint, const PathgridGraph& pathgridGraph,
        const DetourNavigator::AgentBounds& agentBounds, const DetourNavigator::Flags flags,
        const DetourNavigator::AreaCosts& areaCosts, float endTolerance, PathType pathType,
        std::span<const Misc::Vec3f> checkpoints)
    {
        mPath.clear();
        mCell = actor.getCell();

        DetourNavigator::Status status = DetourNavigator::Status::NavMeshNotFound;

        if (!actor.getClass().isPureWaterCreature(actor) && !actor.getClass().isPureFlyingCreature(actor))
        {
            status = buildPathByNavigatorImpl(actor, startPoint, endPoint, agentBounds, flags, areaCosts, endTolerance,
                pathType, checkpoints, std::back_inserter(mPath));
            if (status != DetourNavigator::Status::Success)
                mPath.clear();
        }

        if (status != DetourNavigator::Status::NavMeshNotFound && mPath.empty()
            && (flags & DetourNavigator::Flag_usePathgrid) == 0)
        {
            status = buildPathByNavigatorImpl(actor, startPoint, endPoint, agentBounds,
                flags | DetourNavigator::Flag_usePathgrid, areaCosts, endTolerance, pathType, checkpoints,
                std::back_inserter(mPath));
            if (status != DetourNavigator::Status::Success)
                mPath.clear();
        }

        if (mPath.empty())
            buildPathByPathgridImpl(startPoint, endPoint, pathgridGraph, std::back_inserter(mPath));

        if (status == DetourNavigator::Status::NavMeshNotFound && mPath.empty())
            mPath.push_back(endPoint);

        mConstructed = !mPath.empty();
    }

    DetourNavigator::Status PathFinder::buildPathByNavigatorImpl(const MWWorld::ConstPtr& actor,
        const Misc::Vec3f& startPoint, const Misc::Vec3f& endPoint, const DetourNavigator::AgentBounds& agentBounds,
        const DetourNavigator::Flags flags, const DetourNavigator::AreaCosts& areaCosts, float endTolerance,
        PathType pathType, std::span<const Misc::Vec3f> checkpoints,
        std::back_insert_iterator<std::deque<Misc::Vec3f>> out)
    {
        const MWBase::World& world = *MWBase::Environment::get().getWorld();
        const DetourNavigator::Navigator& navigator = *world.getNavigator();
        const DetourNavigator::Status status = DetourNavigator::findPath(
            navigator, agentBounds, startPoint, endPoint, flags, areaCosts, endTolerance, checkpoints, out);

        if (pathType == PathType::Partial && status == DetourNavigator::Status::PartialPath)
            return DetourNavigator::Status::Success;

        if (status != DetourNavigator::Status::Success)
        {
            Log(Debug::Debug) << "Build path by navigator error: \"" << DetourNavigator::getMessage(status)
                              << "\" for \"" << actor.getClass().getName(actor) << "\" (" << actor.getBase()
                              << ") from " << startPoint << " to " << endPoint << " with flags ("
                              << DetourNavigator::WriteFlags{ flags } << ")";
        }

        return status;
    }

    void PathFinder::buildLimitedPath(const MWWorld::ConstPtr& actor, const Misc::Vec3f& startPoint,
        const Misc::Vec3f& endPoint, const PathgridGraph& pathgridGraph,
        const DetourNavigator::AgentBounds& agentBounds, const DetourNavigator::Flags flags,
        const DetourNavigator::AreaCosts& areaCosts, float endTolerance, PathType pathType)
    {
        const auto navigator = MWBase::Environment::get().getWorld()->getNavigator();
        const auto maxDistance
            = std::min(navigator->getMaxNavmeshAreaRealRadius(), static_cast<float>(Constants::CellSizeInUnits));
        const auto startToEnd = endPoint - startPoint;
        const auto distance = startToEnd.length();
        if (distance <= maxDistance)
            return buildPath(
                actor, startPoint, endPoint, pathgridGraph, agentBounds, flags, areaCosts, endTolerance, pathType);
        const auto end = startPoint + startToEnd * maxDistance / distance;
        buildPath(actor, startPoint, end, pathgridGraph, agentBounds, flags, areaCosts, endTolerance, pathType);
    }
}
