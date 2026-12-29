#ifndef NUMIDIUM_COMPONENTS_ESM_QUATERNION_H
#define NUMIDIUM_COMPONENTS_ESM_QUATERNION_H

#include <components/misc/rotation.hpp>

namespace ESM
{
    // format 0, savegames only
    struct Quaternion
    {
        float mValues[4];

        Quaternion() = default;

        Quaternion(const Misc::Rotation& q)
            : mValues{
                static_cast<float>(q.w()),
                static_cast<float>(q.x()),
                static_cast<float>(q.y()),
                static_cast<float>(q.z()),
            }
        {
        }

        operator Misc::Rotation() const { return Misc::Rotation(mValues[1], mValues[2], mValues[3], mValues[0]); }
    };
}

#endif
