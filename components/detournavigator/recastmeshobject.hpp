#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_RECASTMESHOBJECT_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_RECASTMESHOBJECT_H

#include "areatype.hpp"
#include "objecttransform.hpp"
#include <glm/mat4x4.hpp>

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
        RecastMeshObject(const CollisionShape& shape, const glm::dmat4& transform, AreaType areaType);

        bool update(const glm::dmat4& transform, AreaType areaType);

        const Physics::NavigationShape& getShape() const { return mShape.getShape(); }
        const glm::dmat4& getTransform() const { return mTransform; }
        AreaType getAreaType() const { return mAreaType; }
        const ObjectTransform& getObjectTransform() const { return mShape.getObjectTransform(); }

    private:
        CollisionShape mShape;
        glm::dmat4 mTransform;
        AreaType mAreaType;
        Physics::NavigationShape::Parts mParts;
    };
}

#endif
