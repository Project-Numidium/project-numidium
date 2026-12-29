#ifndef NUMIDIUM_COMPONENTS_RESOURCE_SCENEMANAGER_H
#define NUMIDIUM_COMPONENTS_RESOURCE_SCENEMANAGER_H

#include "resourcemanager.hpp"

namespace Resource
{
    struct SceneModel;
    class ImageManager;
    class NifFileManager;
    class SptFileManager;

    // The cache owns immutable model templates. Each animated instance has its own state.
    class SceneManager final : public ResourceManager<std::shared_ptr<const SceneModel>>
    {
    public:
        SceneManager(const VFS::Manager* vfs, ImageManager& images, NifFileManager& meshes, SptFileManager& trees,
            double expiryDelay);

        std::shared_ptr<const SceneModel> getSceneModel(VFS::Path::NormalizedView path);
        std::shared_ptr<SceneModel> getInstance(VFS::Path::NormalizedView path);
        bool checkLoaded(VFS::Path::NormalizedView path, double referenceTime);
        ImageManager* getImageManager() const { return &mImages; }
        void reportStats(unsigned frame, Misc::FrameStats* stats) const override;

    private:
        ImageManager& mImages;
        NifFileManager& mMeshes;
        SptFileManager& mTrees;
    };
}

#endif
