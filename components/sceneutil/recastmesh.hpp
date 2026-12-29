#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_RECASTMESH_H
#define NUMIDIUM_COMPONENTS_SCENEUTIL_RECASTMESH_H

#include <components/render/debuggeometry.hpp>

namespace DetourNavigator
{
    class RecastMesh;
    struct RecastSettings;
}

namespace SceneUtil
{
    std::shared_ptr<const Render::DebugGeometry> createRecastMeshGroup(
        const DetourNavigator::RecastMesh& recastMesh, const DetourNavigator::RecastSettings& settings);
}

#endif
