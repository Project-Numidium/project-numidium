#include "actorspaths.hpp"
#include <components/misc/vector.hpp>

#include "vismask.hpp"

#include <components/detournavigator/settings.hpp>
#include <components/sceneutil/agentpath.hpp>



#include "../mwbase/world.hpp"

#include <algorithm>

namespace MWRender
{
    ActorsPaths::ActorsPaths(std::shared_ptr<Render::DebugOverlay> root, bool enabled)
        : mOverlay(root)
        , mEnabled(enabled)
    {
    }

    ActorsPaths::~ActorsPaths()
    {
        if (mEnabled)
            disable();
    }

    bool ActorsPaths::toggle()
    {
        if (mEnabled)
            disable();
        else
            enable();

        return mEnabled;
    }

    void ActorsPaths::update(const MWWorld::ConstPtr& actor, const std::deque<Misc::Vec3f>& path,
        const DetourNavigator::AgentBounds& agentBounds, const Misc::Vec3f& start, const Misc::Vec3f& end,
        const DetourNavigator::Settings& settings)
    {
        if (!mEnabled)
            return;

        const auto group = mGroups.find(actor.mRef);
        if (group != mGroups.end())
            mOverlay->erase(group->second.mNode);

        std::shared_ptr<const Render::DebugGeometry> newGroup
            = SceneUtil::createAgentPathGroup(path, agentBounds, start, end, settings.mRecast);

        mOverlay->insert(newGroup);
        mGroups.insert_or_assign(group, actor.mRef, Group{ actor.mCell, std::move(newGroup) });
    }

    void ActorsPaths::remove(const MWWorld::ConstPtr& actor)
    {
        const auto group = mGroups.find(actor.mRef);
        if (group != mGroups.end())
        {
            mOverlay->erase(group->second.mNode);
            mGroups.erase(group);
        }
    }

    void ActorsPaths::removeCell(const MWWorld::CellStore* const store)
    {
        for (auto it = mGroups.begin(); it != mGroups.end();)
        {
            if (it->second.mCell == store)
            {
                mOverlay->erase(it->second.mNode);
                it = mGroups.erase(it);
            }
            else
                ++it;
        }
    }

    void ActorsPaths::updatePtr(const MWWorld::ConstPtr& old, const MWWorld::ConstPtr& updated)
    {
        const auto it = mGroups.find(old.mRef);
        if (it == mGroups.end())
            return;
        it->second.mCell = updated.mCell;
    }

    void ActorsPaths::enable()
    {
        std::for_each(
            mGroups.begin(), mGroups.end(), [&](const Groups::value_type& v) { mOverlay->insert(v.second.mNode); });
        mEnabled = true;
    }

    void ActorsPaths::disable()
    {
        std::for_each(
            mGroups.begin(), mGroups.end(), [&](const Groups::value_type& v) { mOverlay->erase(v.second.mNode); });
        mEnabled = false;
    }
}
