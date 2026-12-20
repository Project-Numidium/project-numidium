#ifndef NUMIDIUM_COMPONENTS_PHYSICS_STATICQUERIES_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_STATICQUERIES_HPP

#include <components/resource/collisionshape.hpp>

namespace Physics
{
    // Optional, per-world provider for immutable physical placements. The existing
    // scene retains ownership of gameplay IDs, animated objects and terrain.
    struct StaticQueries
    {
        virtual ~StaticQueries() = default;
        virtual BodyHandle add(std::uint32_t placement, const Resource::CollisionShape& shape,
            const Transform& transform, float scale) = 0;
        virtual void remove(BodyHandle handle) = 0;
        virtual std::optional<Hit> cast(const Query& query) const = 0;

        using Factory = std::unique_ptr<StaticQueries> (*)(const char* owner);
        static inline Factory sCreate = nullptr;
    };
}
#endif
