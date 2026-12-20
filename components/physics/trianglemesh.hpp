#ifndef NUMIDIUM_COMPONENTS_PHYSICS_TRIANGLEMESH_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_TRIANGLEMESH_HPP

#include <osg/Vec3f>

#include <array>
#include <cstdint>
#include <vector>

namespace Physics
{
    struct TriangleMesh
    {
        std::vector<osg::Vec3f> mVertices;
        std::vector<std::array<std::uint32_t, 3>> mTriangles;
    };
}
#endif
