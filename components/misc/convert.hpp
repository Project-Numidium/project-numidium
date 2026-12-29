#ifndef NUMIDIUM_COMPONENTS_MISC_CONVERT_H
#define NUMIDIUM_COMPONENTS_MISC_CONVERT_H

#include <components/esm/position.hpp>
#include <components/esm3/loadpgrd.hpp>
#include <components/misc/vector.hpp>

#include <components/misc/float16.hpp>

#include "rotation.hpp"

#include <glm/gtc/packing.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <type_traits>

namespace Misc::Convert
{
    inline Misc::Vec3f makeVec3f(const float* values)
    {
        return Misc::Vec3f(values[0], values[1], values[2]);
    }

    inline Misc::Vec3f makeVec3f(const ESM::Pathgrid::Point& value)
    {
        return Misc::Vec3f(static_cast<float>(value.mX), static_cast<float>(value.mY), static_cast<float>(value.mZ));
    }

    inline Misc::Vec3f makeVec3f(const Misc::float16_t* values)
    {
        // Vertices and UV sets may be half-precision.
        return Misc::Vec3f(
            glm::unpackHalf1x16(values[0]), glm::unpackHalf1x16(values[1]), glm::unpackHalf1x16(values[2]));
    }

    inline Misc::Rotation makeRotation(const float (&rotation)[3])
    {
        return Misc::Rotation(rotation[2], Misc::Vec3f(0, 0, -1)) * Misc::Rotation(rotation[1], Misc::Vec3f(0, -1, 0))
            * Misc::Rotation(rotation[0], Misc::Vec3f(-1, 0, 0));
    }

    inline Misc::Rotation makeRotation(const ESM::Position& position)
    {
        return makeRotation(position.rot);
    }

    inline glm::quat toGlm(const Misc::Rotation& q)
    {
        return glm::quat(q.value());
    }

    static_assert(GLM_CONFIG_CTOR_INIT != GLM_CTOR_INIT_DISABLE, "build with GLM_FORCE_CTOR_INIT, see CMakeLists.txt");

    inline glm::vec2 toGlm(const Misc::Vec2f& v)
    {
        return glm::vec2(v.x(), v.y());
    }

    inline Misc::Vec2f fromGlm(const glm::vec2& v)
    {
        return Misc::Vec2f(v.x, v.y);
    }

    inline glm::vec3 toGlm(const Misc::Vec3f& v)
    {
        return glm::vec3(v.x(), v.y(), v.z());
    }

    inline Misc::Vec3f fromGlm(const glm::vec3& v)
    {
        return Misc::Vec3f(v.x, v.y, v.z);
    }

    inline glm::vec4 toGlm(const Misc::Vec4f& v)
    {
        return glm::vec4(v.x(), v.y(), v.z(), v.w());
    }

    inline Misc::Vec4f fromGlm(const glm::vec4& v)
    {
        return Misc::Vec4f(v.x, v.y, v.z, v.w);
    }

    inline Misc::Vec3d fromGlm(const glm::dvec3& v)
    {
        return { v.x, v.y, v.z };
    }

    inline glm::dvec3 toGlmDouble(const Misc::Vec3d& v)
    {
        return { v.x(), v.y(), v.z() };
    }

    // ESM placements apply negative Z, Y, X rotations in that order.
    inline glm::dquat placementRotation(const float (&rotation)[3])
    {
        return glm::angleAxis(-double(rotation[0]), glm::dvec3(1, 0, 0))
            * glm::angleAxis(-double(rotation[1]), glm::dvec3(0, 1, 0))
            * glm::angleAxis(-double(rotation[2]), glm::dvec3(0, 0, 1));
    }

    inline glm::quat makeGlmQuat(const float (&rotation)[3])
    {
        return glm::quat(placementRotation(rotation));
    }

    inline glm::quat makeGlmQuat(const ESM::Position& position)
    {
        return makeGlmQuat(position.rot);
    }
}

#endif
