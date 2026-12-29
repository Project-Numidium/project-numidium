#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_OFFMESHCONNECTION_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_OFFMESHCONNECTION_H

#include "areatype.hpp"
#include <components/misc/vector.hpp>

#include <tuple>

namespace DetourNavigator
{
    struct OffMeshConnection
    {
        Misc::Vec3f mStart;
        Misc::Vec3f mEnd;
        AreaType mAreaType;
    };

    inline bool operator<(const OffMeshConnection& lhs, const OffMeshConnection& rhs)
    {
        return std::tie(lhs.mStart, lhs.mEnd, lhs.mAreaType) < std::tie(rhs.mStart, rhs.mEnd, rhs.mAreaType);
    }
}

#endif
