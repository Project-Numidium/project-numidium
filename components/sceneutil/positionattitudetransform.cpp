#include "positionattitudetransform.hpp"

#include <components/misc/convert.hpp>
#include <components/render/hierarchy.hpp>

namespace SceneUtil
{

    PositionAttitudeTransform::PositionAttitudeTransform()
        : _scale(1.0, 1.0, 1.0)
    {
    }

    osg::BoundingSphere PositionAttitudeTransform::computeBound() const
    {
        auto bound = osg::Transform::computeBound();
        if (mModel)
        {
            const osg::BoundingBox box(Misc::Convert::toOsg(glm::vec3(mModel->mMin)),
                Misc::Convert::toOsg(glm::vec3(mModel->mMax)));
            osg::Matrix matrix;
            computeLocalToWorldMatrix(matrix, nullptr);
            osg::BoundingBox transformed;
            for (unsigned i = 0; i < 8; ++i)
                transformed.expandBy(box.corner(i) * matrix);
            bound.expandBy(transformed);
        }
        return bound;
    }

    bool PositionAttitudeTransform::computeLocalToWorldMatrix(osg::Matrix& matrix, osg::NodeVisitor*) const
    {
        if (_referenceFrame == RELATIVE_RF)
        {
            matrix.preMultTranslate(_position);
            matrix.preMultRotate(_attitude);
            matrix.preMultScale(_scale);
        }
        else // absolute
        {
            matrix.makeRotate(_attitude);
            matrix.postMultTranslate(_position);
            matrix.preMultScale(_scale);
        }
        return true;
    }

    bool PositionAttitudeTransform::computeWorldToLocalMatrix(osg::Matrix& matrix, osg::NodeVisitor*) const
    {
        if (_scale.x() == 0.0 || _scale.y() == 0.0 || _scale.z() == 0.0)
            return false;

        if (_referenceFrame == RELATIVE_RF)
        {
            matrix.postMultTranslate(-_position);
            matrix.postMultRotate(_attitude.inverse());
            matrix.postMultScale(osg::Vec3f(1.0f / _scale.x(), 1.0f / _scale.y(), 1.0f / _scale.z()));
        }
        else // absolute
        {
            matrix.makeRotate(_attitude.inverse());
            matrix.preMultTranslate(-_position);
            matrix.postMultScale(osg::Vec3f(1.0f / _scale.x(), 1.0f / _scale.y(), 1.0f / _scale.z()));
        }
        return true;
    }

}
