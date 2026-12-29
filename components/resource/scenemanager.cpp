#include "scenemanager.hpp"

#include "errormarker.hpp"
#include "imagemanager.hpp"
#include "model.hpp"
#include "niffilemanager.hpp"
#include "scenemodel.hpp"
#include "sptfilemanager.hpp"

#include <components/debug/debuglog.hpp>
#include <components/vfs/manager.hpp>

namespace Resource
{
    SceneManager::SceneManager(const VFS::Manager* vfs, ImageManager& images, NifFileManager& meshes,
        SptFileManager& trees, double expiryDelay)
        : ResourceManager(vfs, expiryDelay)
        , mImages(images)
        , mMeshes(meshes)
        , mTrees(trees)
    {
    }

    bool SceneManager::checkLoaded(VFS::Path::NormalizedView path, double referenceTime)
    {
        return mCache->checkInObjectCache(path, referenceTime);
    }

    std::shared_ptr<const SceneModel> SceneManager::getSceneModel(VFS::Path::NormalizedView path)
    {
        if (auto cached = mCache->getRefFromObjectCacheOrNone(path))
            return *cached;
        std::shared_ptr<const SceneModel> model;
        try
        {
            model = buildSceneModel(readModel(path, *mVFS, mMeshes, mTrees), path, mImages);
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Cannot build native scene " << path << ": " << error.what();
        }
        if (!model)
        {
            Log(Debug::Warning) << "Using native error marker for " << path;
            for (auto name : { VFS::Path::NormalizedView("meshes/marker_error.nif"),
                     VFS::Path::NormalizedView("meshes/marker_error.dae") })
            {
                if (!mVFS->exists(name) || name.value() == path.value())
                    continue;
                try
                {
                    model = buildSceneModel(readModel(name, *mVFS, mMeshes, mTrees), name, mImages);
                    if (model)
                        break;
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Warning) << "Cannot load " << name << ": " << e.what();
                }
            }
            if (!model)
                model = buildSceneModel(
                    readEmbeddedErrorMarker(), VFS::Path::NormalizedView("meshes/marker_error.nif"), mImages);
            if (!model)
                throw std::runtime_error("Invalid embedded scene marker");
        }
        mCache->addEntryToObjectCache(path.value(), model);
        return model;
    }

    std::shared_ptr<SceneModel> SceneManager::getInstance(VFS::Path::NormalizedView path)
    {
        return getSceneModel(path)->instantiate();
    }

    void SceneManager::reportStats(unsigned frame, Misc::FrameStats* stats) const
    {
        Resource::reportStats("Node", frame, mCache->getStats(), *stats);
    }
}
