#ifndef NUMIDIUM_COMPONENTS_PHYSICS_NAVIGATION_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_NAVIGATION_HPP

#include <components/misc/bounds.hpp>
#include <components/resource/collisionshape.hpp>

#include <glm/mat4x4.hpp>

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace Physics
{
    struct NavigationPart
    {
        glm::dmat4 mTransform;
        Misc::Vec3d mScale;
        bool operator==(const NavigationPart&) const = default;
    };

    // Scale and animated child poses are captured per placement. The mesh itself is shared.
    struct NavigationShape
    {
        using Triangle = std::array<Misc::Vec3f, 3>;
        using Emit = std::function<void(const Triangle&)>;
        using Parts = std::vector<NavigationPart>;

        const void* mIdentity = nullptr;
        std::shared_ptr<const Resource::CollisionShape> mSource;
        bool mAvoid = false;
        std::shared_ptr<const TriangleMesh> mTerrain;
        std::function<Misc::Boundsd(const glm::dmat4&)> mBounds;
        std::function<Parts()> mParts;
        // Procedural and legacy scene-graph shapes without an indexed source.
        std::function<void(const glm::dmat4&, Misc::Vec2f, Misc::Vec2f, const Emit&)> mTriangles;
    };

    struct NavigationInstance
    {
        NavigationShape mSolid;
        NavigationShape mAvoid;
    };
}
#endif
