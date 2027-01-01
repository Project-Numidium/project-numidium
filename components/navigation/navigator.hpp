#ifndef NUMIDIUM_COMPONENTS_NAVIGATION_NAVIGATOR_HPP
#define NUMIDIUM_COMPONENTS_NAVIGATION_NAVIGATOR_HPP

#include "route.hpp"
#include "steering.hpp"
#include <components/misc/vector.hpp>

#include <components/physics/character.hpp>

#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace SceneUtil
{
    class WorkQueue;
}

namespace Navigation
{
    struct PathNetwork;
}

namespace DetourNavigator
{
    class RecastMesh;
    struct TileBounds;
}

namespace Navigation
{
    class Navigator;
    struct TileBuild;

    // Shared by all actors in one authoritative simulation, including private worlds.
    class TileQueue
    {
    public:
        TileQueue();
        ~TileQueue();
        void beginStep();

    private:
        friend class Navigator;
        std::unique_ptr<SceneUtil::WorkQueue> mWorkers;
        std::vector<std::shared_ptr<TileBuild>> mPending;
        unsigned mSnapshots = 0;
    };

    // Transient state for one actor. Neither routes nor collision queries belong in saves or replication.
    struct Agent
    {
        std::weak_ptr<const Navigator> mNavigator;
        Route mRoute;
        Obstacle mObstacle;
        Misc::Vec3f mGoal;
        Misc::Vec3f mPrevious;
        Misc::Vec2f mSmoothedVelocity;
        float mReaction = 0;
        bool mWandering = false;
    };

    struct SteeringSettings
    {
        float mRadius = 0;
        float mMaxSpeed = 0;
        float mAcceleration = 0;
        float mTurning = 0;
        bool mPreferPathgrid = false;
    };

    struct Steering
    {
        Misc::Vec3f mVelocity;
        float mYaw;
    };

    // A streamed collision region, in world units. The owning scene replaces it when geometry changes.
    class Navigator : public std::enable_shared_from_this<Navigator>
    {
    public:
        using MeshProvider
            = std::function<std::shared_ptr<DetourNavigator::RecastMesh>(const DetourNavigator::TileBounds&)>;

        Navigator(MeshProvider provider, std::shared_ptr<const PathNetwork> grid,
            std::span<const std::shared_ptr<const PathNetwork>> neighbours, const Physics::CharacterSettings& shape);
        ~Navigator();

        const Physics::CharacterSettings& shape() const;
        Route findRoute(const Misc::Vec3f& from, const Misc::Vec3f& to, bool wander = false) const;
        std::optional<Misc::Vec3f> wanderPoint(
            const Misc::Vec3f& home, const Misc::Vec3f& position, float radius, float random) const;
        std::optional<Steering> steer(Agent& agent, const Misc::Vec3f& position, float yaw, const Misc::Vec3f& goal,
            float speed, float duration, bool wander, TileQueue* queue = nullptr, SteeringSettings settings = {}) const;
        std::optional<Misc::Vec3f> nextPoint(Agent& agent, const Misc::Vec3f& position, const Misc::Vec3f& goal,
            float speed, float duration, bool wander, TileQueue* queue = nullptr, SteeringSettings settings = {}) const;

    private:
        friend class TileQueue;
        // A missing result means tiles are pending. An empty route is a completed search.
        std::optional<Route> tryFindRoute(
            const Misc::Vec3f& from, const Misc::Vec3f& to, bool wander, TileQueue* queue) const;
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
