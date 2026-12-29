#ifndef NUMIDIUM_COMPONENTS_ESM_VECTOR3_H
#define NUMIDIUM_COMPONENTS_ESM_VECTOR3_H

#include <components/misc/vector.hpp>

namespace ESM
{
    // format 0, savegames only
    struct Vector3
    {
        float mValues[3];

        Vector3() = default;

        Vector3(const Misc::Vec3f& v)
            : mValues{ v.x(), v.y(), v.z() }
        {
        }

        operator Misc::Vec3f() const { return Misc::Vec3f(mValues[0], mValues[1], mValues[2]); }
    };
}

#endif
