#ifndef NUMIDIUM_COMPONENTS_PHYSICS_WORLDQUERIES_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_WORLDQUERIES_HPP

#include <components/resource/collisionshape.hpp>

#include <array>
#include <functional>
#include <span>

namespace Physics
{
    struct BodyContact
    {
        std::uint32_t mOther;
        Point mOnSelf;
        Point mOnOther;
        Point mNormal; // From the tested body toward the other body.
        bool mMeshSurface;
        float mDepth;
    };

    // The development entry points select one provider for all physical world casts.
    struct WorldQueries
    {
        virtual ~WorldQueries() = default;
        virtual BodyHandle add(std::uint32_t placement, const Resource::CollisionShape& shape,
            const Transform& transform, float scale, Layer layer) = 0;
        virtual std::vector<BodyHandle> addAssembly(std::uint32_t placement, const Resource::CollisionShape& shape,
            const Transform& transform, float scale, bool settle, bool simulate)
            = 0;
        virtual RigidState readBody(BodyHandle handle) const = 0;
        virtual void writeBody(BodyHandle handle, const RigidState& state) = 0;
        virtual void simulate(float seconds, const DynamicsSettings& settings, std::span<const Pusher> actors) = 0;
        virtual void remove(BodyHandle handle) = 0;
        virtual void setEnabled(BodyHandle handle, bool enabled) = 0;
        virtual void setTransform(BodyHandle handle, const Transform& transform) = 0;
        virtual std::optional<Hit> cast(const Query& query, const Box* box = nullptr,
            Layer mask = Layer::All) const = 0;
        virtual std::vector<Hit> sweepBody(BodyHandle body, Point from, Point to, const BodyFilter& filter) const = 0;
        virtual std::vector<BodyContact> bodyContacts(
            BodyHandle body, const BodyFilter& filter, std::optional<Point> at = {}) const = 0;
        virtual std::uint32_t placement(BodyHandle handle) const = 0;
        virtual std::vector<Contact> contacts(Point center, const QueryShape& shape,
            const BodyFilter& filter) const = 0;
        virtual bool overlaps(BodyHandle handle, const Transform& pose, const Occupant& actor) const = 0;
        virtual Bounds bounds(BodyHandle handle) const = 0;
        // Diagnostic callback under the provider read lock. Do not re-enter the scene.
        using DrawTriangle = std::function<void(Point, Point, Point)>;
        virtual void debugTriangles(const DrawTriangle& emit) const = 0;
        virtual std::vector<std::uint32_t> candidates(Point from, Point to) const = 0;

        // The legacy desktop terrain has distinct ray and sweep triangulations.
        virtual std::array<BodyHandle, 2> addClientTerrain(
            const Resource::Heightfield& field, const Transform& transform) = 0;

        static void preloadTerrain(const Resource::Heightfield& field);
        static void preload(const Resource::CollisionShape& shape);
        static std::unique_ptr<WorldQueries> create(const char* owner);
    };
}
#endif
