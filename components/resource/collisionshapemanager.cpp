#include "collisionshapemanager.hpp"

#include "niffilemanager.hpp"
#include "cachestats.hpp"

#include <components/misc/pathhelpers.hpp>
#include <components/nif/collisionloader.hpp>

namespace Resource
{
    CollisionShapeManager::CollisionShapeManager(const VFS::Manager* vfs, NifFileManager& files, double expiryDelay,
        SceneLoader sceneLoader)
        : ResourceManager(vfs, expiryDelay)
        , mFiles(files)
        , mSceneLoader(std::move(sceneLoader))
    {
    }

    std::shared_ptr<const CollisionShape> CollisionShapeManager::getShape(VFS::Path::NormalizedView name)
    {
        if (auto cached = mCache->getRefFromObjectCache(name))
            return cached;
        const auto ext = Misc::getFileExtension(name.value());
        if (Misc::isLegacySceneExtension(ext) || (mSceneLoader && ext == "spt"))
            return {};
        auto source = mSceneLoader && ext != "nif" ? mSceneLoader(name) : Nif::CollisionLoader().load(*mFiles.get(name));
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
