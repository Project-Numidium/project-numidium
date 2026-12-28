#ifndef NUMIDIUM_COMPONENTS_MISC_CONVERT_H
#define NUMIDIUM_COMPONENTS_MISC_CONVERT_H

#include <osg/Matrixd>

#include <components/esm/position.hpp>
#include <components/esm3/loadpgrd.hpp>

#include <components/misc/float16.hpp>

#include <osg/Matrixf>
#include <osg/Quat>
#include <osg/Vec2f>
#include <osg/Vec3f>
#include <osg/Vec4f>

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
    inline osg::Vec3f makeOsgVec3f(const float* values)
    {
        return osg::Vec3f(values[0], values[1], values[2]);
    }

    inline osg::Vec3f makeOsgVec3f(const ESM::Pathgrid::Point& value)
    {
        return osg::Vec3f(static_cast<float>(value.mX), static_cast<float>(value.mY), static_cast<float>(value.mZ));
    }

    inline osg::Vec3f makeOsgVec3f(const Misc::float16_t* values)
    {
        // Vertices and UV sets may be half-precision.
        // OSG doesn't have a way to pass half-precision data at the moment.
        return osg::Vec3f(
            glm::unpackHalf1x16(values[0]), glm::unpackHalf1x16(values[1]), glm::unpackHalf1x16(values[2]));
    }


    inline osg::Quat makeOsgQuat(const float (&rotation)[3])
    {
        return osg::Quat(rotation[2], osg::Vec3f(0, 0, -1)) * osg::Quat(rotation[1], osg::Vec3f(0, -1, 0))
            * osg::Quat(rotation[0], osg::Vec3f(-1, 0, 0));
    }

    inline osg::Quat makeOsgQuat(const ESM::Position& position)
    {
        return makeOsgQuat(position.rot);
    }


    // OSG <-> glm converters.
    //
    // OSG stores osg::Matrix row-major with row-vector convention (v * M);
    // glm stores glm::mat4 column-major with column-vector convention (M * v).
    // Row-major-times-row-vector and column-major-times-column-vector cancel
    // out: the two representations share the same 16-float memory image and
    // encode the same transformation, so make_mat4 and Matrixf(ptr) round-trip
    // exactly WITHOUT a transpose, provided the caller also flips the
    // multiplication order to match the new convention. This is covered by
    // MiscConvertGlm.MatrixTranslationPreservesTransform and
    // MiscConvertGlm.MatrixRotationPreservesTransform.
    static_assert(sizeof(glm::mat4) == sizeof(osg::Matrixf));
    static_assert(std::is_same_v<glm::mat4::value_type, osg::Matrixf::value_type>);
    static_assert(GLM_CONFIG_CTOR_INIT != GLM_CTOR_INIT_DISABLE, "build with GLM_FORCE_CTOR_INIT, see CMakeLists.txt");

    inline glm::vec2 toGlm(const osg::Vec2f& v)
    {
        return glm::vec2(v.x(), v.y());
    }

    inline osg::Vec2f toOsg(const glm::vec2& v)
    {
        return osg::Vec2f(v.x, v.y);
    }

    inline glm::vec3 toGlm(const osg::Vec3f& v)
    {
        return glm::vec3(v.x(), v.y(), v.z());
    }

    inline osg::Vec3f toOsg(const glm::vec3& v)
    {
        return osg::Vec3f(v.x, v.y, v.z);
    }

    inline glm::vec4 toGlm(const osg::Vec4f& v)
    {
        return glm::vec4(v.x(), v.y(), v.z(), v.w());
    }

    inline osg::Vec4f toOsg(const glm::vec4& v)
    {
        return osg::Vec4f(v.x, v.y, v.z, v.w);
    }

    inline glm::mat4 toGlm(const osg::Matrixf& m)
    {
        return glm::make_mat4(m.ptr());
    }

    inline osg::Matrixf toOsg(const glm::mat4& m)
    {
        return osg::Matrixf(m[0][0], m[0][1], m[0][2], m[0][3], m[1][0], m[1][1], m[1][2], m[1][3], m[2][0], m[2][1],
            m[2][2], m[2][3], m[3][0], m[3][1], m[3][2], m[3][3]);
    }

    inline glm::quat toGlm(const osg::Quat& q)
    {
        return glm::quat(
            static_cast<float>(q.w()), static_cast<float>(q.x()), static_cast<float>(q.y()), static_cast<float>(q.z()));
    }

    inline osg::Quat toOsg(const glm::quat& q)
    {
        return osg::Quat(q.x, q.y, q.z, q.w);
    }

    inline osg::Quat toOsg(const glm::dquat& q)
    {
        return osg::Quat(q.x, q.y, q.z, q.w);
    }

    inline osg::Vec3d toOsg(const glm::dvec3& v)
    {
        return { v.x, v.y, v.z };
    }

    inline glm::dvec3 toGlmDouble(const osg::Vec3d& v)
    {
        return { v.x(), v.y(), v.z() };
    }

    inline glm::dmat4 toGlmDouble(const osg::Matrixd& m)
    {
        return glm::make_mat4(m.ptr());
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
