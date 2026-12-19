#ifndef NUMIDIUM_COMPONENTS_PHYSICS_QUERY_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_QUERY_HPP

#include <cstdint>
#include <functional>
#include <optional>

namespace Physics
{
    struct Point
    {
        float mX = 0, mY = 0, mZ = 0;
        bool operator==(const Point&) const = default;
    };

    struct ActorBounds
    {
        float mRadius = 16;
        float mHeight = 120;
        bool operator==(const ActorBounds&) const = default;
    };

    struct Occupant
    {
        Point mFeet;
        ActorBounds mBounds;
    };

    using BodyFilter = std::function<bool(std::uint32_t)>;

    // Both endpoints are shape centers. Height includes the two hemispheres.
    struct Query
    {
        Point mFrom;
        Point mTo;
        float mRadius = 0;
        float mHeight = 0;
        bool mOverlap = false;
        bool mCylinder = false;
        const BodyFilter* mFilter = nullptr;
        bool mVisual = false;
    };

    struct Hit
    {
        Point mPosition;
        Point mNormal;
        float mFraction;
        std::optional<std::uint32_t> mBodyId{};
    };

    // Test the same upright, feet-anchored cylinder used for actor movement.
    std::optional<Hit> castActor(const Query& query, const Occupant& actor);

    using Cast = std::function<std::optional<Hit>(const Query&)>;
}
#endif
