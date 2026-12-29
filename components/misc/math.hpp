#ifndef NUMIDIUM_COMPONENTS_MISC_MATH_H
#define NUMIDIUM_COMPONENTS_MISC_MATH_H

#include <components/misc/vector.hpp>

namespace Misc
{
    inline Misc::Vec3f getVectorToLine(const Misc::Vec3f& position, const Misc::Vec3f& a, const Misc::Vec3f& b)
    {
        Misc::Vec3f direction = b - a;
        direction.normalize();
        return (position - a) ^ direction;
    }
}

#endif
