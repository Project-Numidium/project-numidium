#include "recastmeshobject.hpp"

namespace DetourNavigator
{
    RecastMeshObject::RecastMeshObject(const CollisionShape& shape, const osg::Matrixd& transform, AreaType areaType)
        : mShape(shape)
        , mTransform(transform)
        , mAreaType(areaType)
        , mParts(getShape().mParts())
    {
    }

    bool RecastMeshObject::update(const osg::Matrixd& transform, AreaType areaType)
    {
        auto parts = getShape().mParts();
        if (mTransform == transform && mAreaType == areaType && mParts == parts)
            return false;
        mTransform = transform;
        mAreaType = areaType;
        mParts = std::move(parts);
        return true;
    }
}
