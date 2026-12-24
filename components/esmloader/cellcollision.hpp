#ifndef NUMIDIUM_COMPONENTS_ESMLOADER_CELLCOLLISION_HPP
#define NUMIDIUM_COMPONENTS_ESMLOADER_CELLCOLLISION_HPP

#include <components/physics/scene.hpp>
#include <optional>
#include <string_view>

namespace VFS
{
    class Manager;
}

namespace EsmLoader
{
    struct CellContent;
    // Copies of the returned loader share source meshes across all cells using the same content.
    Physics::InteractionMeshLoader cacheInteractionMeshes(Physics::InteractionMeshLoader load);
    std::shared_ptr<const Resource::CollisionShape> loadInteractionMesh(
        const Resource::CollisionShape& body, const VFS::Manager& vfs);
    void loadCollision(CellContent& cell, const VFS::Manager& vfs);
    std::optional<Physics::Scene::LocalBounds> itemBounds(std::string_view model, const VFS::Manager& vfs);
}
#endif
