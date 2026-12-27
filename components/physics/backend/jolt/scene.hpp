#ifndef NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_SCENE_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_SCENE_HPP

#include <components/physics/worldqueries.hpp>

namespace Physics::Jolt
{
    // Query scenes allocate simulation resources only on the authoritative fixed tick.
    class Scene
    {
    public:
        static constexpr unsigned sCapacity = 16384;

        enum class Usage { All, Rays, Hulls };

        Scene();
        ~Scene();

        BodyHandle add(std::uint32_t placement, const Resource::CollisionShape& shape, const Transform& transform = {},
            Layer layer = Layer::World, float scale = 1, Usage usage = Usage::All,
            const Resource::RigidPart* dynamic = nullptr);
        std::vector<BodyHandle> addAssembly(std::uint32_t placement, const Resource::CollisionShape& shape,
            const Transform& transform, float scale, bool settle, bool simulate);
        RigidState readBody(BodyHandle handle) const;
        void writeBody(BodyHandle handle, const RigidState& state);
        void simulate(float seconds, const DynamicsSettings& settings, std::span<const Pusher> actors);
        void move(BodyHandle handle, Point position);
        void setTransform(BodyHandle handle, const Transform& transform);
        void remove(BodyHandle handle);
        void setEnabled(BodyHandle handle, bool enabled);
        std::optional<Hit> cast(const Query& query, const QueryFilter& filter = {}, const Box* box = nullptr) const;
        std::vector<Contact> contacts(Point center, const QueryShape& shape, const BodyFilter& filter) const;
        std::vector<Hit> sweepBody(BodyHandle handle, Point from, Point to, const BodyFilter& filter) const;
        std::vector<BodyContact> bodyContacts(
            BodyHandle handle, const BodyFilter& filter, std::optional<Point> at = {}) const;
        bool overlaps(BodyHandle handle, const Transform& pose, const Occupant& actor) const;
        Bounds bounds(BodyHandle handle) const;
        void debugTriangles(const WorldQueries::DrawTriangle& emit) const;
        std::vector<std::uint32_t> candidates(Point from, Point to) const;
        std::uint32_t placement(BodyHandle handle) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}
#endif
