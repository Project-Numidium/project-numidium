#ifndef NUMIDIUM_MWRENDER_ROTATECONTROLLER_H
#define NUMIDIUM_MWRENDER_ROTATECONTROLLER_H

#include <glm/gtc/quaternion.hpp>
#include <osg/Quat>

namespace MWRender
{
    // Procedural aiming is applied after the authored pose, in actor space.
    class RotateController
    {
    public:
        void setEnabled(bool enabled) { mEnabled = enabled; }
        void setOffset(const osg::Vec3f& offset);
        void setRotate(const osg::Quat& rotate);
        void apply(glm::dmat4& local, const glm::dmat4& parent) const;

    private:
        bool mEnabled = true;
        glm::dvec3 mOffset{};
        glm::dquat mRotation{ 1., 0., 0., 0. };
    };
}

#endif
