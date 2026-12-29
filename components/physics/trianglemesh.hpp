#ifndef NUMIDIUM_COMPONENTS_PHYSICS_TRIANGLEMESH_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_TRIANGLEMESH_HPP

#include <array>
#include <components/misc/vector.hpp>
#include <cstdint>
#include <vector>

namespace Physics
{
    struct TriangleMesh
    {
        std::vector<Misc::Vec3f> mVertices;
        std::vector<std::array<std::uint32_t, 3>> mTriangles;
    };
}
#endif
