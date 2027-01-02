#ifndef NUMIDIUM_COMPONENTS_PHYSICS_SCENE_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_SCENE_HPP

#include "scenequery.hpp"
#include "character.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <vector>

namespace Navigation
{
    class Navigator;
    struct PathNetwork;
}

namespace Resource
{
    struct CollisionShape;
}

namespace Physics
{
    using PartTrack = std::function<std::vector<RigidState>(float progress)>;

    struct Body
    {
        std::uint32_t mId;
        std::shared_ptr<const Resource::CollisionShape> mShape;
        Transform mTransform;
        float mScale = 1;
        Layer mLayer = Layer::World;
        bool mNoSettle = false;
        PartTrack mTrack;
        PartTrack mReturnTrack;
    };

    using Geometry = std::vector<Body>;
    using InteractionMeshLoader
        = std::function<std::shared_ptr<const Resource::CollisionShape>(const Resource::CollisionShape&)>;

    struct WorldQueries;

    // Geometry can be shared. Broadphase state and transforms belong to one simulation.
    class Scene
    {
    public:
        explicit Scene(const Geometry& geometry, std::shared_ptr<const Navigation::PathNetwork> grid = {},
            std::vector<std::shared_ptr<const Navigation::PathNetwork>> neighbours = {}, InteractionMeshLoader loadMesh = {},
            std::optional<DynamicsSettings> dynamics = {}, bool simulate = false);
        using RigidPoses = std::map<std::uint32_t, std::vector<RigidState>>;
        const RigidPoses& rigidPoses() const;
        bool addRagdoll(const Body& body, std::span<const RigidState> saved);
        void removeRagdoll(std::uint32_t id);
        bool articulated(std::uint32_t id) const;
        bool hasTrack(std::uint32_t id) const;
        std::vector<RigidState> setProgress(std::uint32_t id, float progress, bool closing = false,
            const PartTrack* sequence = nullptr);
        bool overlapsAt(std::uint32_t id, float progress, const Occupant& actor, bool closing = false) const;
        // Transfer keyframed parts to simulation, or register their matching replica poses.
        bool releaseParts(std::uint32_t id, std::span<const RigidState> poses);
        void setRigidPoses(std::uint32_t id, std::span<const RigidState> poses);
        void simulate(float seconds, std::span<const Pusher> actors);
        ~Scene();
        const WorldQueries& debugQueries() const;

        BodyHandle handle(std::uint32_t placement) const;
        std::optional<std::uint32_t> placement(BodyHandle handle) const;
        // Casts report a world-space contact and a fraction of the center path. Equal hits retain the
        // backend traversal order. A stationary cast misses. Use contactTest for initial penetration.
        std::optional<Hit> rayCast(Point from, Point to, const QueryFilter& filter = {}, bool visual = false) const;
        std::optional<Hit> sphereCast(Point from, Point to, float radius, const QueryFilter& filter = {}) const;
        std::optional<Hit> capsuleCast(Point from, Point to, Capsule shape, const QueryFilter& filter = {}) const;
        std::optional<Hit> cylinderCast(Point from, Point to, Cylinder shape, const QueryFilter& filter = {}) const;
        std::optional<Hit> shapeCast(Point from, Point to, const QueryShape& shape, const QueryFilter& filter = {}) const;
        std::optional<Hit> findSupport(Point center, const QueryShape& shape, float distance,
            const QueryFilter& filter = {}) const;
        bool overlap(Point center, const QueryShape& shape, const QueryFilter& filter = {}) const;
        bool contactTest(Point center, const QueryShape& shape, BodyHandle body) const;
        std::vector<Contact> getContacts(Point center, const QueryShape& shape, const QueryFilter& filter = {}) const;
        std::optional<Bounds> getBounds(BodyHandle body) const;
        struct LocalBounds
        {
            Point mCenter;
            Point mHalfExtents;
            Point mMin;
        };
        static LocalBounds localBounds(const std::shared_ptr<const Resource::CollisionShape>& shape);

        // Compatibility entry point for shared gameplay, prediction and Luau.
        std::optional<Hit> cast(const Query& query) const;
        std::optional<Hit> castInteraction(Point from, Point to, const BodyFilter& filter = {}) const;
        // No result for references without a solid body, such as loose items.
        std::optional<bool> canReachBody(Point eyes, std::uint32_t target, float distance,
            const BodyFilter& filter = {}, std::optional<Point> hit = {}, float margin = 0) const;
        bool hasInteractionLineOfSight(Point from, Point to, std::uint32_t target, const BodyFilter& filter = {}) const;
        bool hasLineOfSight(Point from, Point to, std::uint32_t target, const BodyFilter& filter = {}) const;
        std::shared_ptr<const Navigation::Navigator> navigation(const CharacterSettings& shape = {});
        bool hasLinkedPathPoints(std::uint32_t owner) const;
        bool setLinkedPathPointsEnabled(std::uint32_t owner, bool enabled);
        bool overlaps(std::uint32_t id, const Transform& transform, const Occupant& actor) const;
        void setTransform(std::uint32_t id, const Transform& transform, bool settled = true);
        void setEnabled(std::uint32_t id, bool enabled);
        void remove(std::uint32_t id);

    private:
        BodyFilter select(const QueryFilter& filter) const;
        bool contacts(Point center, const QueryShape& shape, const QueryFilter& filter,
            std::vector<Contact>* results) const;

        struct Impl;
        std::shared_ptr<Impl> mImpl;
    };
}
#endif
