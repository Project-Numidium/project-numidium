#ifndef NUMIDIUM_MWPHYSICS_CONSTANTS_H
#define NUMIDIUM_MWPHYSICS_CONSTANTS_H

namespace MWPhysics
{
    static constexpr float sGroundOffset = 1.0f;
    static constexpr float sCollisionMargin = 0.2f;
    // Allow for a small amount of penetration to prevent numerical precision issues from causing the "unstuck"ing code
    // to run unnecessarily Currently set to 0 because having the "unstuck"ing code run whenever possible prevents some
    // glitchy snagging issues
    static constexpr float sAllowedPenetration = 0.0f;
}

#endif
