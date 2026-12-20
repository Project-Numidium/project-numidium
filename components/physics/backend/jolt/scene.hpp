#ifndef NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_SCENE_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_JOLT_SCENE_HPP

#include <components/resource/collisionshape.hpp>

namespace Physics::Jolt
{
    // Single-threaded query scene. No dynamics or gameplay rules.
    class Scene
    {
    public:
        static constexpr unsigned sCapacity = 16384;

        Scene();
        ~Scene();

        BodyHandle add(std::uint32_t placement, const Resource::CollisionShape& shape,
            const Transform& transform = {}, Layer layer = Layer::World, float scale = 1);
        void move(BodyHandle handle, Point position);
        void remove(BodyHandle handle);
        std::optional<Hit> cast(const Query& query, const QueryFilter& filter = {}) const;
        std::uint32_t placement(BodyHandle handle) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}
#endif
