#ifndef MISC_MATHUTIL_H
#define MISC_MATHUTIL_H

#include <components/misc/convert.hpp>
#include <components/misc/vector.hpp>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cmath>
#include <type_traits>

namespace Misc
{
    /// Normalizes given angle to the range [-PI, PI]. E.g. PI*3/2 -> -PI/2.
    inline double normalizeAngle(double angle)
    {
        double fullTurns = angle / (2 * std::numbers::pi) + 0.5;
        return (fullTurns - floor(fullTurns) - 0.5) * (2 * std::numbers::pi);
    }

    /// Rotates given 2d vector counterclockwise. Angle is in radians.
    inline Misc::Vec2f rotateVec2f(Misc::Vec2f vec, float angle)
    {
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        return Misc::Vec2f(c * vec.x() - s * vec.y(), s * vec.x() + c * vec.y());
    }

    namespace Detail
    {
        // Keep these in double: near pitch = +/- pi/2, float gives errors of about 1e-3 rad.
        // Mismatched return type is *intentional* - OSG implicitly narrows Vec3d to Vec3f.

        inline Misc::Vec3f eulerAnglesXZ(const glm::dvec3& forward)
        {
            return Misc::Vec3d(-std::asin(forward.z), 0, std::atan2(forward.x, forward.y));
        }

        inline Misc::Vec3f eulerAnglesZYX(const glm::dvec3& forward, const glm::dvec3& up)
        {
            const double y = -std::asin(up.x);
            const double x = std::atan2(up.y, up.z);
            // Gameplay rotation composition composes in the reverse order of glm's. The osg original was
            // Quat(x, X) * Quat(y, Y), so the operands are swapped here.
            const glm::dquat q = glm::angleAxis(y, glm::dvec3(0, 1, 0)) * glm::angleAxis(x, glm::dvec3(1, 0, 0));
            const glm::dvec3 forwardZ = q * forward;
            return Misc::Vec3d(x, y, std::atan2(forwardZ.x, forwardZ.y));
        }

        inline glm::dvec3 forward(const glm::dquat& q)
        {
            return glm::normalize(q * glm::dvec3(0, 1, 0));
        }

        inline glm::dvec3 up(const glm::dquat& q)
        {
            return glm::normalize(q * glm::dvec3(0, 0, 1));
        }

        // osg stores row-major with row-vector semantics: row 1 is the image of the local +Y axis. In
        // glm::make_mat4(osg.ptr()) column-major storage that same row is column 1, and row 2 is column 2.
        inline glm::dvec3 forward(const glm::mat4& m)
        {
            return glm::normalize(glm::dvec3(m[1]));
        }

        inline glm::dvec3 up(const glm::mat4& m)
        {
            return glm::normalize(glm::dvec3(m[2]));
        }

        inline glm::dvec3 toDouble(const Misc::Vec3f& v)
        {
            return glm::dvec3(v.x(), v.y(), v.z());
        }
    }

    inline Misc::Vec3f toEulerAnglesXZ(const Misc::Vec3f& forward)
    {
        return Detail::eulerAnglesXZ(Detail::toDouble(forward));
    }

    inline Misc::Vec3f toEulerAnglesXZ(const glm::quat& quat)
    {
        return Detail::eulerAnglesXZ(Detail::forward(glm::dquat(quat)));
    }

    inline Misc::Vec3f toEulerAnglesXZ(const Misc::Rotation& quat)
    {
        return Detail::eulerAnglesXZ(Detail::forward(quat.value()));
    }

    inline Misc::Vec3f toEulerAnglesXZ(const glm::mat4& m)
    {
        return Detail::eulerAnglesXZ(Detail::forward(m));
    }

    inline Misc::Vec3f toEulerAnglesZYX(const Misc::Vec3f& forward, const Misc::Vec3f& up)
    {
        return Detail::eulerAnglesZYX(Detail::toDouble(forward), Detail::toDouble(up));
    }

    inline Misc::Vec3f toEulerAnglesZYX(const glm::quat& quat)
    {
        const glm::dquat q(quat);
        return Detail::eulerAnglesZYX(Detail::forward(q), Detail::up(q));
    }

    inline Misc::Vec3f toEulerAnglesZYX(const Misc::Rotation& quat)
    {
        const glm::dquat q = quat.value();
        return Detail::eulerAnglesZYX(Detail::forward(q), Detail::up(q));
    }

    inline Misc::Vec3f toEulerAnglesZYX(const glm::mat4& m)
    {
        return Detail::eulerAnglesZYX(Detail::forward(m), Detail::up(m));
    }

    template <class T>
    bool isPowerOfTwo(T x)
    {
        static_assert(std::is_integral_v<T>);
        return ((x > 0) && ((x & (x - 1)) == 0));
    }

    inline int nextPowerOfTwo(int v)
    {
        if (isPowerOfTwo(v))
            return v;
        int depth = 0;
        while (v)
        {
            v >>= 1;
            depth++;
        }
        return 1 << depth;
    }
}

#endif
