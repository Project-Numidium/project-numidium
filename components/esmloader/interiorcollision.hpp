#ifndef NUMIDIUM_COMPONENTS_ESMLOADER_INTERIORCOLLISION_HPP
#define NUMIDIUM_COMPONENTS_ESMLOADER_INTERIORCOLLISION_HPP

#include <components/physics/scene.hpp>
#include <string_view>

namespace VFS
{
    class Manager;
}

namespace EsmLoader
{
    struct InteriorCell;
    // Copies of the returned loader share source meshes across all cells using the same content.
    Physics::InteractionMeshLoader cacheInteractionMeshes(Physics::InteractionMeshLoader load);
    std::shared_ptr<const Resource::CollisionShape> loadInteractionMesh(
        const Resource::CollisionShape& body, const VFS::Manager& vfs);
    void loadActorHeights(InteriorCell& interior, const VFS::Manager& vfs);
    void loadCollision(InteriorCell& interior, const VFS::Manager& vfs);
    Physics::Point itemBase(std::string_view model, const VFS::Manager& vfs);
}
#endif
