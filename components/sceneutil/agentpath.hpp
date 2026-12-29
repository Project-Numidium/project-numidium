#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_AGENTPATH_H
#define NUMIDIUM_COMPONENTS_SCENEUTIL_AGENTPATH_H

#include <components/misc/vector.hpp>
#include <components/render/debuggeometry.hpp>

#include <deque>


namespace DetourNavigator
{
    struct RecastSettings;
    struct AgentBounds;
}

namespace SceneUtil
{
    std::shared_ptr<const Render::DebugGeometry> createAgentPathGroup(const std::deque<Misc::Vec3f>& path,
        const DetourNavigator::AgentBounds& agentBounds, const Misc::Vec3f& start, const Misc::Vec3f& end,
        const DetourNavigator::RecastSettings& settings);
}

#endif
