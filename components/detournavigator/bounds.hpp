#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_BOUNDS_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_BOUNDS_H

#include <components/misc/vector.hpp>

namespace DetourNavigator
{
    struct Bounds
    {
        Misc::Vec3f mMin;
        Misc::Vec3f mMax;
    };

    inline bool isEmpty(const Bounds& value)
    {
        return value.mMin == value.mMax;
    }
}

#endif
