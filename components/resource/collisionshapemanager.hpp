#ifndef NUMIDIUM_COMPONENTS_RESOURCE_COLLISIONSHAPEMANAGER_HPP
#define NUMIDIUM_COMPONENTS_RESOURCE_COLLISIONSHAPEMANAGER_HPP

#include "collisionshape.hpp"
#include "resourcemanager.hpp"
#include <functional>

namespace osg
{
    class Node;
}

namespace Resource
{
    class NifFileManager;

    std::shared_ptr<const CollisionShape> loadSceneCollision(osg::Node& node, VFS::Path::NormalizedView name);

    // Content-local cache. The geometry and its animation bindings outlive the parsed NIF.
    class CollisionShapeManager final : public ResourceManager<std::shared_ptr<const CollisionShape>>
    {
    public:
        using SceneLoader = std::function<std::shared_ptr<const CollisionShape>(VFS::Path::NormalizedView)>;
        CollisionShapeManager(const VFS::Manager* vfs, NifFileManager& files, double expiryDelay,
            SceneLoader sceneLoader = {});

        std::shared_ptr<const CollisionShape> getShape(VFS::Path::NormalizedView name);
        void reportStats(unsigned int frameNumber, osg::Stats* stats) const override;

    private:
        NifFileManager& mFiles;
        SceneLoader mSceneLoader;
    };
}
#endif
