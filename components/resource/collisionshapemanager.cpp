#include "collisionshapemanager.hpp"

#include "cachestats.hpp"
#include "colladacollision.hpp"
#include "niffilemanager.hpp"

#include <components/misc/pathhelpers.hpp>
#include <components/nif/collisionloader.hpp>
#include <components/vfs/manager.hpp>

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
        const auto ext = Misc::getFileExtension(name.value());
        if (ext != "nif" && ext != "dae")
            return {};
        auto source = ext == "dae" ? loadColladaCollision(name, *mVFS->get(name))
                                   : Nif::CollisionLoader().load(*mFiles.get(name));
        if (!source)
            return {};
        mCache->addEntryToObjectCache(name.value(), source);
        return source;
    }

    void CollisionShapeManager::reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const
    {
        Resource::reportStats("Collision geometry", frameNumber, mCache->getStats(), *stats);
    }
}
