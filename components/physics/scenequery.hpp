#ifndef NUMIDIUM_COMPONENTS_PHYSICS_SCENEQUERY_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_SCENEQUERY_HPP

#include "query.hpp"

#include <variant>

namespace Physics
{
    enum class Layer : std::uint32_t
    {
        World = 1 << 0,
        Terrain = 1 << 1,
        Actor = 1 << 2,
        Door = 1 << 3,
        Projectile = 1 << 4,
        Water = 1 << 5,
        Interaction = 1 << 6,
        Camera = 1 << 7,
        Dynamic = 1 << 8,
        Trigger = 1 << 9,
        All = (1 << 10) - 1,
    };

    constexpr Layer operator|(Layer a, Layer b)
    {
        return static_cast<Layer>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
    }

    struct QueryFilter
    {
        Layer mMask = Layer::All;
        BodyHandle mIgnore{};
        BodyFilter mAccept{};

        bool accepts(Layer layer, BodyHandle body, std::uint32_t placement) const
        {
            return (static_cast<std::uint32_t>(layer) & static_cast<std::uint32_t>(mMask)) != 0
                && (!mIgnore || mIgnore != body) && (!mAccept || mAccept(placement));
        }
    };

    struct Sphere
    {
        float mRadius;
    };

    struct Capsule
    {
        float mRadius;
        float mHeight;
    };

    struct Cylinder
    {
        float mRadius;
        float mHeight;
    };

    struct Box
    {
        Point mHalfExtents;
    };

    // Hulls are centered, upright, and use full heights including capsule caps.
    using QueryShape = std::variant<Sphere, Capsule, Cylinder, Box>;

    struct Contact
    {
        BodyHandle mBody;
        Point mPosition;
        Point mNormal; // From the scene surface toward the probe.
        float mDepth;
    };
}
#endif
