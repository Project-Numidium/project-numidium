#ifndef NUMIDIUM_COMPONENTS_RESOURCE_FOREACHCOLLISIONOBJECT_H
#define NUMIDIUM_COMPONENTS_RESOURCE_FOREACHCOLLISIONOBJECT_H

#include <components/esm/position.hpp>
#include <components/resource/collisionshape.hpp>
#include <memory>

#include <osg/ref_ptr>

#include <functional>
#include <vector>

namespace ESM
{
    class ReadersCache;
    struct Cell;
}

namespace VFS
{
    class Manager;
}

namespace Resource
{
    class CollisionShapeManager;
}

namespace EsmLoader
{
    struct EsmData;
}

namespace Resource
{
    struct CollisionObject
    {
        std::shared_ptr<const Resource::CollisionShape> mShape;
        ESM::Position mPosition;
        float mScale;
    };

    void forEachCollisionObject(ESM::ReadersCache& readers, const VFS::Manager& vfs,
        Resource::CollisionShapeManager& collisionShapeManager, const EsmLoader::EsmData& esmData,
        std::function<void(const ESM::Cell&, const CollisionObject& object)> callback);
}

#endif
