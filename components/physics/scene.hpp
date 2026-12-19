#ifndef NUMIDIUM_COMPONENTS_PHYSICS_SCENE_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_SCENE_HPP

#include "query.hpp"
#include "character.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace Navigation
{
    class Navigator;
}

namespace ESM
{
    struct Pathgrid;
}

namespace Resource
{
    struct BulletShape;
}

namespace Physics
{
    struct Transform
    {
        Point mPosition;
        float mRotation[4] = { 0, 0, 0, 1 };
    };

    Transform interpolate(const Transform& from, const Transform& to, float progress);

    struct Body
    {
        std::uint32_t mId;
        std::shared_ptr<const Resource::BulletShape> mShape;
        Transform mTransform;
        float mScale = 1;
    };

    using Geometry = std::vector<Body>;
    using InteractionMeshLoader
        = std::function<std::shared_ptr<const Resource::BulletShape>(const Resource::BulletShape&)>;

    // Geometry can be shared. Broadphase state and transforms belong to one simulation.
    class Scene
    {
    public:
        explicit Scene(const Geometry& geometry, std::shared_ptr<const ESM::Pathgrid> grid = {},
            std::vector<std::shared_ptr<const ESM::Pathgrid>> neighbours = {}, InteractionMeshLoader loadMesh = {});
        ~Scene();
        std::optional<Hit> cast(const Query& query) const;
        std::optional<Hit> castInteraction(Point from, Point to, const BodyFilter& filter = {}) const;
        // No result for references without a solid body, such as loose items.
        std::optional<bool> canReachBody(Point eyes, std::uint32_t target, float distance,
            const BodyFilter& filter = {}, std::optional<Point> hit = {}, float margin = 0) const;
        bool hasInteractionLineOfSight(Point from, Point to, std::uint32_t target, const BodyFilter& filter = {}) const;
        bool hasLineOfSight(Point from, Point to, std::uint32_t target, const BodyFilter& filter = {}) const;
        std::shared_ptr<const Navigation::Navigator> navigation(const CharacterSettings& shape = {});
        bool overlaps(std::uint32_t id, const Transform& transform, const Occupant& actor) const;
        void setTransform(std::uint32_t id, const Transform& transform, bool settled = true);
        void setEnabled(std::uint32_t id, bool enabled);
        void remove(std::uint32_t id);

    private:
        struct Impl;
        std::shared_ptr<Impl> mImpl;
    };
}
#endif
