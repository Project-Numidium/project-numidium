#ifndef NUMIDIUM_COMPONENTS_MISC_BOUNDINGSPHERE_HPP
#define NUMIDIUM_COMPONENTS_MISC_BOUNDINGSPHERE_HPP

#include <glm/vec3.hpp>

namespace Misc
{
    struct BoundingSphere
    {
        glm::vec3 mCenter{ 0.f };
        float mRadius = -1.f;
    };
}

#endif
