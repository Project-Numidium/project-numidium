#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_NAVMESH_H
#define NUMIDIUM_COMPONENTS_SCENEUTIL_NAVMESH_H

#include <components/render/debuggeometry.hpp>

class dtNavMesh;
struct dtMeshTile;


namespace DetourNavigator
{
    struct Settings;
}

namespace SceneUtil
{
    enum NavMeshTileDrawFlags : unsigned char
    {
        NavMeshTileDrawFlagsOffMeshConnections = 1,
        NavMeshTileDrawFlagsClosedList = 1 << 1,
        NavMeshTileDrawFlagsColorTiles = 1 << 2,
        NavMeshTileDrawFlagsHeat = 1 << 3,
    };

    std::shared_ptr<const Render::DebugGeometry> createNavMeshTileGroup(const dtNavMesh& navMesh,
        const dtMeshTile& meshTile, const DetourNavigator::Settings& settings, unsigned char flags, unsigned minSalt,
        unsigned maxSalt);
}

#endif
