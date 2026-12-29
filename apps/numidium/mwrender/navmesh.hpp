#ifndef NUMIDIUM_MWRENDER_NAVMESH_H
#define NUMIDIUM_MWRENDER_NAVMESH_H

#include <components/detournavigator/tileposition.hpp>
#include <components/detournavigator/version.hpp>
#include <components/misc/guarded.hpp>
#include <components/render/debuggeometry.hpp>
#include <components/settings/navmeshrendermode.hpp>

#include <cstddef>
#include <map>
#include <memory>
#include <vector>

class dtNavMesh;


namespace DetourNavigator
{
    class NavMeshCacheItem;
    struct Settings;
}

namespace SceneUtil
{
    class WorkQueue;
}

namespace MWRender
{
    class NavMesh
    {
    public:
        explicit NavMesh(std::shared_ptr<Render::DebugOverlay> root,
            const std::shared_ptr<SceneUtil::WorkQueue>& workQueue, bool enabled, Settings::NavMeshRenderMode mode);
        ~NavMesh();

        bool toggle();

        void update(const std::shared_ptr<Misc::ScopeGuarded<DetourNavigator::NavMeshCacheItem>>& navMesh,
            std::size_t id, const DetourNavigator::Settings& settings);

        void reset();

        void enable();

        void disable();

        bool isEnabled() const { return mEnabled; }

        void setMode(Settings::NavMeshRenderMode value);

    private:
        struct Tile
        {
            DetourNavigator::Version mVersion;
            std::shared_ptr<const Render::DebugGeometry> mGroup;
        };

        struct LessByTilePosition;
        struct CreateNavMeshTileGroups;
        struct DeallocateCreateNavMeshTileGroups;

        std::shared_ptr<Render::DebugOverlay> mOverlay;
        std::shared_ptr<SceneUtil::WorkQueue> mWorkQueue;
        bool mEnabled;
        Settings::NavMeshRenderMode mMode;
        std::size_t mId;
        DetourNavigator::Version mVersion;
        std::map<DetourNavigator::TilePosition, Tile> mTiles;
        std::vector<std::shared_ptr<CreateNavMeshTileGroups>> mWorkItems;
    };
}

#endif
