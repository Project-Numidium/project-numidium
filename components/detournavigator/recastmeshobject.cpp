#include "recastmeshobject.hpp"
#include <glm/mat4x4.hpp>

namespace DetourNavigator
{
    RecastMeshObject::RecastMeshObject(const CollisionShape& shape, const glm::dmat4& transform, AreaType areaType)
        : mShape(shape)
        , mTransform(transform)
        , mAreaType(areaType)
        , mParts(getShape().mParts())
    {
    }

    bool RecastMeshObject::update(const glm::dmat4& transform, AreaType areaType)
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
