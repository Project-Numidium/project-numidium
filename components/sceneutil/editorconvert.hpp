#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_EDITORCONVERT_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_EDITORCONVERT_HPP

#include <components/misc/convert.hpp>
#include <osg/Matrixd>
#include <osg/Matrixf>
#include <osg/Quat>

namespace Misc::Convert
{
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

    inline glm::dmat4 toGlmDouble(const osg::Matrixd& m)
    {
        return glm::make_mat4(m.ptr());
    }

    inline osg::Vec2f toOsg(const glm::vec2& v)
    {
        return { v.x, v.y };
    }
    inline osg::Vec3f toOsg(const glm::vec3& v)
    {
        return { v.x, v.y, v.z };
    }
    inline osg::Vec3d toOsg(const glm::dvec3& v)
    {
        return { v.x, v.y, v.z };
    }
    inline osg::Vec4f toOsg(const glm::vec4& v)
    {
        return { v.x, v.y, v.z, v.w };
    }
    inline glm::vec3 toGlm(const osg::Vec3f& v)
    {
        return { v.x(), v.y(), v.z() };
    }
    inline glm::vec4 toGlm(const osg::Vec4f& v)
    {
        return { v.x(), v.y(), v.z(), v.w() };
    }
    inline glm::vec2 toGlm(const osg::Vec2f& v)
    {
        return { v.x(), v.y() };
    }
    inline glm::dvec3 toGlmDouble(const osg::Vec3d& v)
    {
        return { v.x(), v.y(), v.z() };
    }
}
#endif
