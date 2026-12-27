#ifndef NUMIDIUM_COMPONENTS_PHYSICS_QUERY_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_QUERY_HPP

#include "types.hpp"

#include <components/misc/constants.hpp>

#include <cstdint>
#include <functional>
#include <optional>

namespace Physics
{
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
        float mMaxSlope = Constants::sMaxSlope; // Degrees, for upright support contacts.
        float mUpwardEscape = 0; // Opt-in tolerance at the foot of a rising character cylinder.
        const PenetrationSink* mPenetrations = nullptr; // Synchronous overlap query, outward normals.
        bool mIgnoreDynamic = false;
    };

    struct Hit
    {
        Point mPosition;
        Point mNormal;
        float mFraction;
        std::optional<std::uint32_t> mBodyId{}; // External placement identity, when available.
        BodyHandle mBody{};
    };

    // Test the same upright, feet-anchored cylinder used for actor movement.
    std::optional<Hit> castActor(const Query& query, const Occupant& actor);

    using Cast = std::function<std::optional<Hit>(const Query&)>;
}
#endif
