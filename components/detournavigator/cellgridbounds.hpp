#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_CELLGRIDBOUNDS_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_CELLGRIDBOUNDS_H

#include <components/misc/vector.hpp>

namespace DetourNavigator
{
    struct CellGridBounds
    {
        Misc::Vec2i mCenter;
        int mHalfSize;
    };
}

#endif
