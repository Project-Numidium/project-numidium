#ifndef NUMIDIUM_MWRENDER_RECASTMESH_H
#define NUMIDIUM_MWRENDER_RECASTMESH_H

#include <components/detournavigator/recastmeshtiles.hpp>
#include <components/detournavigator/version.hpp>
#include <components/render/debuggeometry.hpp>

namespace DetourNavigator
{
    struct Settings;
}

namespace MWRender
{
    class RecastMesh
    {
    public:
        RecastMesh(std::shared_ptr<Render::DebugOverlay> root, bool enabled);
        ~RecastMesh();

        bool toggle();

        void update(const DetourNavigator::RecastMeshTiles& recastMeshTiles, const DetourNavigator::Settings& settings);

        void reset();

        void enable();

        void disable();

        bool isEnabled() const { return mEnabled; }

    private:
        struct Group
        {
            DetourNavigator::Version mVersion;
            std::shared_ptr<const Render::DebugGeometry> mValue;
        };

        std::shared_ptr<Render::DebugOverlay> mOverlay;
        bool mEnabled;
        std::map<DetourNavigator::TilePosition, Group> mGroups;
    };
}

#endif
