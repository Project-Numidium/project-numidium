#ifndef NUMIDIUM_ESMLOADER_STATICINTERIOR_H
#define NUMIDIUM_ESMLOADER_STATICINTERIOR_H

#include "interior.hpp"
#include "worldcontent.hpp"

namespace EsmLoader
{
    // Visible models are independent of the simulation's collision placements.
    struct StaticInterior
    {
        Interior mLighting;
        std::vector<Placement> mModels;
    };

    StaticInterior describeStaticInterior(const WorldContent& world, float viewDistance);
}

#endif
