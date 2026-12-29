#ifndef NUMIDIUM_MWPHYSICS_OCCUPANCY_HPP
#define NUMIDIUM_MWPHYSICS_OCCUPANCY_HPP

#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>

#include <algorithm>
#include <cmath>

namespace MWPhysics
{
    // AI wander tests a sphere against the actor's broadphase box, even for cylinders.
    struct Occupancy
    {
        Misc::Vec3d mCenter;
        Misc::Vec3d mHalf;

        void update(const Misc::Vec3d& center, const Misc::Rotation& rotation, const Misc::Vec3d& half)
        {
            mCenter = center;
            const auto basis = glm::mat3_cast(rotation.value());
            // Existing updated proxies include the contact breaking distance on each face.
            constexpr double padding = 0.02;
            for (int i = 0; i < 3; ++i)
                mHalf[i] = std::abs(basis[0][i]) * half.x() + std::abs(basis[1][i]) * half.y()
                    + std::abs(basis[2][i]) * half.z() + padding;
        }

        bool intersects(const Misc::Vec3d& point, double radius) const
        {
            Misc::Vec3d nearest;
            for (int i = 0; i < 3; ++i)
                nearest[i] = std::clamp(point[i], mCenter[i] - mHalf[i], mCenter[i] + mHalf[i]);
            return (nearest - point).length() < radius;
        }
    };
}

#endif
