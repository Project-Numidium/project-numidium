#include "collisionshapemanager.hpp"

#include "niffilemanager.hpp"
#include "cachestats.hpp"

#include <components/nif/collisionloader.hpp>

namespace Resource
{
    CollisionShapeManager::CollisionShapeManager(const VFS::Manager* vfs, NifFileManager& files, double expiryDelay)
        : ResourceManager(vfs, expiryDelay)
        , mFiles(files)
    {
    }

    std::shared_ptr<const CollisionShape> CollisionShapeManager::getShape(VFS::Path::NormalizedView name)
    {
        if (auto cached = mCache->getRefFromObjectCache(name))
            return cached;
        auto source = Nif::CollisionLoader().load(*mFiles.get(name));
        mCache->addEntryToObjectCache(name.value(), source);
        return source;
    }

    void CollisionShapeManager::reportStats(unsigned int frameNumber, osg::Stats* stats) const
    {
        Resource::reportStats("Collision geometry", frameNumber, mCache->getStats(), *stats);
    }
}
