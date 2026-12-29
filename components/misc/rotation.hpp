#ifndef NUMIDIUM_COMPONENTS_MISC_ROTATION_HPP
#define NUMIDIUM_COMPONENTS_MISC_ROTATION_HPP

#include <components/misc/vector.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Misc
{
    // Gameplay rotations are composed in application order. GLM applies the right operand first.
    class Rotation
    {
        glm::dquat mValue{ 1, 0, 0, 0 };

    public:
        Rotation() = default;
        explicit Rotation(const glm::dquat& q)
            : mValue(q)
        {
        }
        Rotation(double x, double y, double z, double w)
            : mValue(w, x, y, z)
        {
        }
        Rotation(double radians, const Misc::Vec3d& axis)
        {
            if (axis.length2() > 1e-20)
                mValue = glm::angleAxis(radians, glm::normalize(axis.mValue));
        }
        Rotation(double x, const Misc::Vec3d& a, double y, const Misc::Vec3d& b, double z, const Misc::Vec3d& c)
            : Rotation(Rotation(x, a) * Rotation(y, b) * Rotation(z, c))
        {
        }

        static Rotation between(const Misc::Vec3d& from, const Misc::Vec3d& to)
        {
            if (from.length2() == 0 || to.length2() == 0)
                return {};
            const auto a = glm::normalize(from.mValue), b = glm::normalize(to.mValue);
            const double cosine = glm::clamp(glm::dot(a, b), -1., 1.);
            if (cosine < -1. + 1e-12)
            {
                const auto axis
                    = glm::normalize(glm::cross(a, std::abs(a.x) < .6 ? glm::dvec3(1, 0, 0) : glm::dvec3(0, 1, 0)));
                return Rotation(glm::dquat(0., axis));
            }
            return Rotation(glm::normalize(glm::dquat(1. + cosine, glm::cross(a, b))));
        }
        const glm::dquat& value() const { return mValue; }
        double x() const { return mValue.x; }
        double y() const { return mValue.y; }
        double z() const { return mValue.z; }
        double w() const { return mValue.w; }
        Rotation inverse() const { return Rotation(glm::inverse(mValue)); }
        Rotation operator*(const Rotation& next) const { return Rotation(next.mValue * mValue); }
        bool operator==(const Rotation&) const = default;
        Misc::Vec3f operator*(const Misc::Vec3f& point) const
        {
            const auto v = glm::quat(mValue) * glm::vec3(point.x(), point.y(), point.z());
            return { v.x, v.y, v.z };
        }
        Misc::Vec3d operator*(const Misc::Vec3d& point) const
        {
            const auto v = mValue * point.mValue;
            return { v.x, v.y, v.z };
        }
        glm::dmat4 pose(const Misc::Vec3d& position) const
        {
            auto matrix = glm::mat4_cast(mValue);
            matrix[3] = glm::dvec4(position.mValue, 1.);
            return matrix;
        }
    };

    inline Misc::Vec3f translation(const glm::mat4& transform)
    {
        return { transform[3].x, transform[3].y, transform[3].z };
    }
}
#endif
