#include "rotatecontroller.hpp"

namespace MWRender
{
    void RotateController::setOffset(const osg::Vec3f& offset)
    {
        mOffset = { offset.x(), offset.y(), offset.z() };
    }

    void RotateController::setRotate(const osg::Quat& rotate)
    {
        mRotation = { rotate.w(), rotate.x(), rotate.y(), rotate.z() };
    }

    void RotateController::apply(glm::dmat4& local, const glm::dmat4& parent) const
    {
        if (!mEnabled)
            return;
        auto orientation = glm::dmat3(parent * local);
        for (int i = 0; i < 3; ++i)
        {
            const auto length = glm::length(orientation[i]);
            if (length == 0.)
                return;
            orientation[i] /= length;
        }
        const auto world = glm::quat_cast(orientation);
        const auto inverse = glm::inverse(world);
        local *= glm::mat4_cast(inverse * mRotation * world);
        local[3] += glm::dvec4(inverse * mOffset, 0.);
    }
}
