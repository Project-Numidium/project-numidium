#ifndef NUMIDIUM_COMPONENTS_RESOURCE_COLLISIONSHAPEMANAGER_HPP
#define NUMIDIUM_COMPONENTS_RESOURCE_COLLISIONSHAPEMANAGER_HPP

#include "collisionshape.hpp"
#include "resourcemanager.hpp"

namespace Resource
{
    class NifFileManager;

    // Content-local cache. The geometry and its animation bindings outlive the parsed NIF.
    class CollisionShapeManager final : public ResourceManager<std::shared_ptr<const CollisionShape>>
    {
    public:
        CollisionShapeManager(const VFS::Manager* vfs, NifFileManager& files, double expiryDelay);

        std::shared_ptr<const CollisionShape> getShape(VFS::Path::NormalizedView name);
        void reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const override;

    private:
        NifFileManager& mFiles;
    };
}
#endif
