#ifndef NUMIDIUM_MWRENDER_ROTATECONTROLLER_H
#define NUMIDIUM_MWRENDER_ROTATECONTROLLER_H

#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>
#include <glm/gtc/quaternion.hpp>

namespace MWRender
{
    // Procedural aiming is applied after the authored pose, in actor space.
    class RotateController
    {
    public:
        void setEnabled(bool enabled) { mEnabled = enabled; }
        void setOffset(const Misc::Vec3f& offset);
        void setRotate(const Misc::Rotation& rotate);
        void apply(glm::dmat4& local, const glm::dmat4& parent) const;

    private:
        bool mEnabled = true;
        glm::dvec3 mOffset{};
        glm::dquat mRotation{ 1., 0., 0., 0. };
    };
}

#endif
