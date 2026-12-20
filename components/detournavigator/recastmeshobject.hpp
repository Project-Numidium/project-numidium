#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_RECASTMESHOBJECT_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_RECASTMESHOBJECT_H

#include "areatype.hpp"
#include "objecttransform.hpp"

#include <components/physics/navigation.hpp>

namespace DetourNavigator
{
    class CollisionShape
    {
    public:
        CollisionShape(Physics::NavigationShape shape, const ObjectTransform& transform)
            : mShape(std::move(shape))
            , mObjectTransform(transform)
        {
        }

        const Physics::NavigationShape& getShape() const { return mShape; }
        const ObjectTransform& getObjectTransform() const { return mObjectTransform; }

    private:
        Physics::NavigationShape mShape;
        ObjectTransform mObjectTransform;
    };

    class RecastMeshObject
    {
    public:
        RecastMeshObject(const CollisionShape& shape, const osg::Matrixd& transform, AreaType areaType);

        bool update(const osg::Matrixd& transform, AreaType areaType);

        const Physics::NavigationShape& getShape() const { return mShape.getShape(); }
        const osg::Matrixd& getTransform() const { return mTransform; }
        AreaType getAreaType() const { return mAreaType; }
        const ObjectTransform& getObjectTransform() const { return mShape.getObjectTransform(); }

    private:
        CollisionShape mShape;
        osg::Matrixd mTransform;
        AreaType mAreaType;
        Physics::NavigationShape::Parts mParts;
    };
}

#endif
