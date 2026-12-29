#ifndef NUMIDIUM_MWMECHANICS_MOVINGTARGET_H
#define NUMIDIUM_MWMECHANICS_MOVINGTARGET_H

#include <components/misc/vector.hpp>

namespace MWMechanics
{
    /// Actor a magic bolt is aimed at, used to lead the shot if the actor is moving
    struct MovingTarget
    {
        Misc::Vec3f mPosition; // Point to aim at
        Misc::Vec3f mVelocity;
    };
}

#endif
