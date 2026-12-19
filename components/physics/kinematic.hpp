#ifndef NUMIDIUM_COMPONENTS_PHYSICS_KINEMATIC_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_KINEMATIC_HPP

#include <algorithm>
#include <cmath>

namespace Physics
{
    // A linear track between two authored poses. Reversing preserves speed.
    struct KinematicMotion
    {
        float mFrom = 0;
        float mTo = 1;
        float mSecondsPerUnit = 1;
        double mStart = 0;
        bool mPaused = false;

        float sample(double now) const
        {
            if (mPaused || now <= mStart)
                return mFrom;
            const float distance = static_cast<float>((now - mStart) / mSecondsPerUnit);
            return mFrom < mTo ? std::min(mFrom + distance, mTo) : std::max(mFrom - distance, mTo);
        }

        bool operator==(const KinematicMotion&) const = default;
    };
}

#endif
