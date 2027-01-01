#include "navigator.hpp"
#include <components/misc/vector.hpp>

#include "pathgrid.hpp"
#include "pathnetwork.hpp"

#include <components/detournavigator/agentbounds.hpp>
#include <components/detournavigator/findsmoothpath.hpp>
#include <components/detournavigator/makenavmesh.hpp>
#include <components/detournavigator/navmeshdata.hpp>
#include <components/detournavigator/offmeshconnectionsmanager.hpp>
#include <components/detournavigator/preparednavmeshdata.hpp>
#include <components/detournavigator/raycast.hpp>
#include <components/misc/mathutil.hpp>
#include <components/physics/character.hpp>
#include <components/sceneutil/workqueue.hpp>

#include <algorithm>
#include <exception>
#include <limits>
#include <set>

namespace Navigation
{
    namespace
    {
        // Keep server simulation independent of a connected client's settings.cfg.
        const DetourNavigator::Settings settings = [] {
            DetourNavigator::Settings result{};
            result.mRecast = { .mCellHeight = 0.2f,
                .mCellSize = 0.2f,
                .mDetailSampleDist = 6,
                .mDetailSampleMaxError = 1,
                .mMaxClimb = Constants::sStepSizeUp,
                .mMaxSimplificationError = 1.3f,
                .mMaxSlope = Constants::sMaxSlope,
                .mRecastScaleFactor = 1.f / 34,
                .mBorderSize = 16,
                .mMaxEdgeLen = 12,
                .mMaxVertsPerPoly = 6,
                .mRegionMergeArea = 400,
                .mRegionMinArea = 64,
                .mTileSize = 128,
                .mMaxLogLevel = Debug::Warning };
            result.mDetour = { .mMaxPolys = 4096,
                .mMaxNavMeshQueryNodes = 2048,
                .mMaxPolygonPathSize = 1024,
                .mMaxSmoothPathSize = 1024 };
            result.mMaxTilesNumber = 1024;
            return result;
        }();

        Misc::Vec3f toMesh(const Misc::Vec3f& position)
        {
            return toNavMeshCoordinates(settings.mRecast, position);
        }

        Misc::Vec3f linkPosition(const Misc::Vec3f& point)
        {
            auto result = toMesh(point);
            const auto& recast = settings.mRecast;
            const auto tile = makeTileBounds(recast, getTilePosition(recast, result));
            // Recast adds and removes a voxel border. Rounding can leave a point on the
            // tile seam outside both polygons, so keep link endpoints just inside their tile.
            for (int axis = 0; axis < 2; ++axis)
            {
                auto& coordinate = result[axis * 2];
                const float margin
                    = 4 * std::numeric_limits<float>::epsilon() * std::max(getTileSize(recast), std::abs(coordinate));
                coordinate = std::clamp(coordinate, tile.mMin[axis] + margin, tile.mMax[axis] - margin);
            }
            return result;
        }
    }

    struct TileBuild final : SceneUtil::WorkItem
    {
        std::weak_ptr<const Navigator> mOwner;
        DetourNavigator::TilePosition mTile;
        DetourNavigator::AgentBounds mBounds;
        std::shared_ptr<const DetourNavigator::RecastMesh> mMesh;
        std::vector<DetourNavigator::OffMeshConnection> mLinks;
        DetourNavigator::NavMeshData mData;
        std::exception_ptr mError;

        void doWork() override
        {
            try
            {
                const auto prepared = prepareNavMeshTileData(*mMesh, {}, mTile, mBounds, settings.mRecast);
                if (prepared)
                    mData = makeNavMeshTileData(*prepared, mLinks, mBounds, mTile, settings.mRecast);
            }
            catch (...)
            {
                mError = std::current_exception();
            }
        }
    };

    struct Navigator::Impl
    {
        Physics::CharacterSettings mShape;
        DetourNavigator::AgentBounds mBounds;
        Misc::Vec3f mHalfExtents;
        MeshProvider mProvider;
        std::shared_ptr<const Navigation::PathNetwork> mGrid;
        std::unique_ptr<PathgridGraph> mGraph;
        DetourNavigator::OffMeshConnectionsManager mLinks{ settings.mRecast };
        std::set<DetourNavigator::TilePosition> mBuilt;
        dtNavMesh mNavigation;
        dtNavMeshQuery mQuery;

        void addLinks(const Navigation::PathNetwork& grid)
        {
            for (const auto& edge : grid.mEdges)
            {
                const auto start = linkPosition(grid.mPoints.at(edge.first));
                const auto end = linkPosition(grid.mPoints.at(edge.second));
                mLinks.add(DetourNavigator::ObjectId(&grid), { start, end, DetourNavigator::AreaType_pathgrid });
            }
        }

        void install(TileBuild& build)
        {
            if (build.mError)
                std::rethrow_exception(build.mError);
            auto& data = build.mData;
            const auto& tile = build.mTile;
            if (!mBuilt.insert(tile).second || !data.mValue)
                return;
            if (dtStatusSucceed(mNavigation.addTile(data.mValue.get(), data.mSize, DT_TILE_FREE_DATA, 0, nullptr)))
                data.mValue.release();
            else
                Log(Debug::Warning) << "Failed to add server navigation tile " << tile.x() << ", " << tile.y();
        }

        bool prepare(const Navigator& owner, const Misc::Vec3f& start, const Misc::Vec3f& end, TileQueue* queue)
        {
            bool ready = true;
            // Include space to go around obstacles outside the direct corridor.
            const auto a = getTilePosition(settings.mRecast, start);
            const auto b = getTilePosition(settings.mRecast, end);
            for (int x = std::min(a.x(), b.x()) - 1; x <= std::max(a.x(), b.x()) + 1; ++x)
                for (int y = std::min(a.y(), b.y()) - 1; y <= std::max(a.y(), b.y()) + 1; ++y)
                {
                    const DetourNavigator::TilePosition tile(x, y);
                    if (mBuilt.contains(tile))
                        continue;
                    if (queue)
                    {
                        // Bound both collision extraction per simulation tick and queued memory.
                        if (queue->mSnapshots >= 2 || queue->mPending.size() >= 6)
                            return false;
                        ready = false;
                        if (std::any_of(queue->mPending.begin(), queue->mPending.end(), [&](const auto& job) {
                                return job->mTile == tile && job->mOwner.lock().get() == &owner;
                            }))
                            continue;
                        ++queue->mSnapshots;
                    }

                    // Only the simulation thread can inspect the scene or change the Detour mesh.
                    auto mesh = mProvider(makeRealTileBoundsWithBorder(settings.mRecast, tile));
                    if (!mesh || isEmpty(*mesh))
                    {
                        mBuilt.insert(tile);
                        continue;
                    }
                    auto job = std::make_shared<TileBuild>();
                    job->mOwner = owner.weak_from_this();
                    job->mTile = tile;
                    job->mBounds = mBounds;
                    job->mMesh = std::move(mesh);
                    job->mLinks = mLinks.get(tile);
                    if (queue)
                    {
                        queue->mWorkers->addWorkItem(job);
                        queue->mPending.push_back(std::move(job));
                    }
                    else
                    {
                        job->doWork();
                        install(*job);
                    }
                }
            return ready;
        }

        bool clear(const Misc::Vec3f& from, const Misc::Vec3f& to) const
        {
            const auto hit
                = DetourNavigator::raycast(mQuery, mHalfExtents, toMesh(from), toMesh(to), DetourNavigator::Flag_walk);
            return hit && (fromNavMeshCoordinates(settings.mRecast, *hit) - to).length2() <= 1;
        }
    };

    TileQueue::TileQueue()
        : mWorkers(std::make_unique<SceneUtil::WorkQueue>(2))
    {
    }

    TileQueue::~TileQueue() = default;

    void TileQueue::beginStep()
    {
        mSnapshots = 0;
        std::erase_if(mPending, [](const auto& job) {
            if (!job->isDone())
                return false;
            // Unloading a scene or replacing its geometry invalidates its navigator.
            if (const auto owner = job->mOwner.lock())
            {
                try
                {
                    owner->mImpl->install(*job);
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Error) << "Failed to build server navigation tile: " << e.what();
                }
            }
            return true;
        });
    }

    std::size_t PathNetwork::closestPoint(const Misc::Vec3f& position) const
    {
        if (mPoints.empty())
            throw std::invalid_argument("Path network has no points");
        const auto nearest = std::min_element(mPoints.begin(), mPoints.end(), [&](const auto& a, const auto& b) {
            return (a - position).length2() < (b - position).length2();
        });
        return static_cast<std::size_t>(nearest - mPoints.begin());
    }

    std::shared_ptr<const PathNetwork> PathNetwork::routingGrid(const std::set<std::uint32_t>& disabled) const
    {
        // Remove endpoints too, otherwise nearest-point queries can select an isolated node.
        auto grid = std::make_shared<Navigation::PathNetwork>();
        const auto count = mPoints.size();
        std::vector<std::size_t> remap(count);
        for (const auto owner : disabled)
            for (const auto i : mLinks.at(owner))
                remap.at(i) = count;
        for (std::size_t i = 0; i < count; ++i)
        {
            if (remap[i] == count)
                continue;
            remap[i] = grid->mPoints.size();
            const auto& p = mPoints[i];
            grid->mPoints.push_back(p);
        }
        for (const auto& [start, end] : mEdges)
        {
            const auto a = remap.at(start);
            const auto b = remap.at(end);
            if (a == count || b == count)
                continue;
            grid->mEdges.push_back({ a, b });
        }
        return grid;
    }

    Navigator::Navigator(MeshProvider provider, std::shared_ptr<const Navigation::PathNetwork> grid,
        std::span<const std::shared_ptr<const Navigation::PathNetwork>> neighbours, const Physics::CharacterSettings& shape)
        : mImpl(std::make_unique<Impl>())
    {
        mImpl->mShape = shape;
        mImpl->mBounds
            = { DetourNavigator::CollisionShapeType::Cylinder, { shape.mRadius, shape.mRadius, shape.mHeight / 2 } };
        mImpl->mHalfExtents = toMesh(mImpl->mBounds.mHalfExtents);
        mImpl->mProvider = std::move(provider);
        if (grid && !grid->mPoints.empty())
        {
            mImpl->mGrid = std::move(grid);
            mImpl->mGraph = std::make_unique<PathgridGraph>(mImpl->mGrid);
            mImpl->addLinks(*mImpl->mGrid);
        }
        for (const auto& neighbour : neighbours)
            if (neighbour)
                mImpl->addLinks(*neighbour);
        initEmptyNavMesh(settings, mImpl->mNavigation);
        if (dtStatusFailed(mImpl->mQuery.init(&mImpl->mNavigation, settings.mDetour.mMaxNavMeshQueryNodes)))
            throw std::runtime_error("Could not initialize server navigation query");
    }

    Navigator::~Navigator() = default;

    const Physics::CharacterSettings& Navigator::shape() const
    {
        return mImpl->mShape;
    }

    Route Navigator::findRoute(const Misc::Vec3f& from, const Misc::Vec3f& to, bool wander) const
    {
        return tryFindRoute(from, to, wander, nullptr).value();
    }

    std::optional<Route> Navigator::tryFindRoute(
        const Misc::Vec3f& from, const Misc::Vec3f& to, bool wander, TileQueue* queue) const
    {
        using namespace DetourNavigator;
        // Match PathFinder::buildLimitedPath. Distant goals advance one cell at a time.
        const auto offset = to - from;
        const float distance = offset.length();
        const auto goal
            = distance > Constants::CellSizeInUnits ? from + offset * (Constants::CellSizeInUnits / distance) : to;
        const auto start = toMesh(from);
        const auto end = toMesh(goal);
        if (!mImpl->prepare(*this, start, end, queue))
            return std::nullopt;

        Route route;
        const auto search = [&](Flags flags) {
            route.clear();
            auto output = std::back_inserter(route);
            return findSmoothPath(mImpl->mQuery, mImpl->mHalfExtents, start, end, flags, AreaCosts{}, settings.mDetour,
                       0, ToNavMeshCoordinatesSpan<const Misc::Vec3f>({}, settings.mRecast),
                       FromNavMeshCoordinatesIterator(output, settings.mRecast))
                == Status::Success
                && !route.empty();
        };
        // Like AiPackage, prefer the mesh for wandering and retry with pathgrid links when needed.
        if ((wander && search(Flag_walk)) || search(Flag_walk | Flag_usePathgrid))
            return route;
        route.clear();
        if (mImpl->mGraph)
            buildPathgridRoute(
                from, goal, *mImpl->mGraph, {},
                [this](const auto& a, const auto& b) { return mImpl->clear(a, b); }, std::back_inserter(route));
        return route;
    }

    std::optional<Misc::Vec3f> Navigator::wanderPoint(
        const Misc::Vec3f& home, const Misc::Vec3f& position, float radius, float random) const
    {
        if (!mImpl->mGrid)
            return {};
        const auto& grid = *mImpl->mGrid;
        const auto start = grid.closestPoint(position);
        std::vector<std::size_t> candidates;
        for (std::size_t i = 0; i < grid.mPoints.size(); ++i)
        {
            if (i != start && (grid.mPoints[i] - home).length2() <= radius * radius
                && mImpl->mGraph->isPointConnected(start, i))
                candidates.push_back(i);
        }
        if (candidates.empty())
            return home;
        const auto index = std::min(static_cast<std::size_t>(random * candidates.size()), candidates.size() - 1);
        return grid.mPoints[candidates[index]];
    }

    std::optional<Steering> Navigator::steer(Agent& agent, const Misc::Vec3f& position, float yaw,
        const Misc::Vec3f& goal, float speed, float duration, bool wander, TileQueue* queue,
        SteeringSettings policy) const
    {
        const auto target = nextPoint(agent, position, goal, speed, duration, wander, queue, policy);
        if (!target)
            return {};

        const auto offset = *target - position;
        const float angle = static_cast<float>(Misc::normalizeAngle(std::atan2(offset.x(), offset.y()) - yaw));
        const float distance = std::hypot(offset.x(), offset.y());
        const float turn = turnDelta(angle, std::max(speed, policy.mMaxSpeed), duration, true);
        const float nextYaw = static_cast<float>(Misc::normalizeAngle(yaw + turn));

        agent.mObstacle.update(position, *target, speed, duration);
        const bool evade = agent.mObstacle.isEvading();
        auto direction = evade ? agent.mObstacle.evasion() : smoothMovement(angle, distance * distance);
        direction.normalize();
        if (policy.mTurning > 0 && policy.mAcceleration > 0)
        {
            // Smooth in world space. Otherwise a change in facing rotates the entire
            // velocity vector immediately, even when momentum should carry through a bend.
            const auto desired = Misc::rotateVec2f(direction, -yaw);
            auto change = desired - agent.mSmoothedVelocity;
            const float amount = change.length();
            const float speedChange = std::abs(desired.length() - agent.mSmoothedVelocity.length());
            const float limit = duration * (speedChange < amount * 0.5f ? policy.mTurning : policy.mAcceleration);
            if (amount > limit)
                change *= limit / amount;
            agent.mSmoothedVelocity += change;
            direction = Misc::rotateVec2f(agent.mSmoothedVelocity, yaw);
        }
        const float rate = evade ? speed : std::min(distance / duration, speed);
        return Steering{ { direction.x() * rate, direction.y() * rate, 0 }, nextYaw };
    }

    std::optional<Misc::Vec3f> Navigator::nextPoint(Agent& agent, const Misc::Vec3f& position, const Misc::Vec3f& goal,
        float speed, float duration, bool wander, TileQueue* queue, SteeringSettings policy) const
    {
        const bool changed = agent.mNavigator.lock().get() != this || agent.mWandering != wander
            || (agent.mPrevious - position).length2() > 128 * 128 || (agent.mGoal - goal).length2() > 128 * 128;
        if ((agent.mPrevious - position).length2() > 128 * 128)
            agent.mSmoothedVelocity = {};
        agent.mPrevious = position;
        agent.mReaction -= duration;
        const bool react = changed || agent.mReaction <= 0;
        if (react)
        {
            agent.mReaction = 0.25f;
            if (changed || agent.mRoute.empty() || (agent.mGoal - goal).length2() > 100)
            {
                agent.mNavigator = weak_from_this();
                agent.mWandering = wander;
                agent.mGoal = goal;
                if (changed)
                    agent.mObstacle.clear();
                // Scripted travel can follow the authored route immediately, even while
                // the first navmesh tiles are still being built. Collision still applies.
                std::optional<Route> route;
                if (policy.mPreferPathgrid && mImpl->mGraph)
                {
                    route.emplace();
                    buildPathgridRoute(
                        position, goal, *mImpl->mGraph, {},
                        [](const auto&, const auto&) { return false; }, std::back_inserter(*route));
                }
                if (!route || route->empty())
                    route = tryFindRoute(position, goal, wander, queue);
                if (!route)
                {
                    agent.mRoute.clear();
                    agent.mReaction = 0;
                    return {};
                }
                agent.mRoute = std::move(*route);
            }
        }
        const float radius = policy.mRadius > 0 ? policy.mRadius : mImpl->mShape.mRadius;
        updateRoute(agent.mRoute, position, pointTolerance(std::max(speed, policy.mMaxSpeed), duration, radius), 1,
            { false, react, react }, [this](const auto& a, const auto& b) { return mImpl->clear(a, b); });
        if (agent.mRoute.empty())
            return {};
        return agent.mRoute.front();
    }
}
