#include "recastmesh.hpp"

#include <algorithm>

#include <components/detournavigator/recastmesh.hpp>
#include <components/detournavigator/settings.hpp>
#include <components/sceneutil/recastmesh.hpp>


#include "vismask.hpp"

namespace MWRender
{
    RecastMesh::RecastMesh(std::shared_ptr<Render::DebugOverlay> root, bool enabled)
        : mOverlay(root)
        , mEnabled(enabled)
    {
    }

    RecastMesh::~RecastMesh()
    {
        if (mEnabled)
            disable();
    }

    bool RecastMesh::toggle()
    {
        if (mEnabled)
            disable();
        else
            enable();

        return mEnabled;
    }

    void RecastMesh::update(const DetourNavigator::RecastMeshTiles& tiles, const DetourNavigator::Settings& settings)
    {
        if (!mEnabled)
            return;

        for (auto it = mGroups.begin(); it != mGroups.end();)
        {
            const auto tile = tiles.find(it->first);
            if (tile == tiles.end())
            {
                mOverlay->erase(it->second.mValue);
                it = mGroups.erase(it);
                continue;
            }

            if (it->second.mVersion != tile->second->getVersion())
            {
                const std::shared_ptr<const Render::DebugGeometry> group
                    = SceneUtil::createRecastMeshGroup(*tile->second, settings.mRecast);

                mOverlay->erase(it->second.mValue);
                mOverlay->insert(group);

                it->second.mValue = group;
                it->second.mVersion = tile->second->getVersion();
            }

            ++it;
        }

        for (const auto& [position, mesh] : tiles)
        {
            const auto it = mGroups.find(position);

            if (it != mGroups.end())
            {
                if (it->second.mVersion == mesh->getVersion())
                    continue;

                mOverlay->erase(it->second.mValue);
            }

            const std::shared_ptr<const Render::DebugGeometry> group
                = SceneUtil::createRecastMeshGroup(*mesh, settings.mRecast);

            mGroups.insert_or_assign(it, position, Group{ mesh->getVersion(), group });
            mOverlay->insert(group);
        }
    }

    void RecastMesh::reset()
    {
        std::for_each(mGroups.begin(), mGroups.end(), [&](const auto& v) { mOverlay->erase(v.second.mValue); });
        mGroups.clear();
    }

    void RecastMesh::enable()
    {
        std::for_each(mGroups.begin(), mGroups.end(), [&](const auto& v) { mOverlay->insert(v.second.mValue); });
        mEnabled = true;
    }

    void RecastMesh::disable()
    {
        std::for_each(mGroups.begin(), mGroups.end(), [&](const auto& v) { mOverlay->erase(v.second.mValue); });
        mEnabled = false;
    }
}
