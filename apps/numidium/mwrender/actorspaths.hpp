#ifndef NUMIDIUM_MWRENDER_AGENTSPATHS_H
#define NUMIDIUM_MWRENDER_AGENTSPATHS_H

#include "apps/numidium/mwworld/ptr.hpp"
#include <components/misc/vector.hpp>
#include <components/render/debuggeometry.hpp>

#include <deque>
#include <map>


namespace DetourNavigator
{
    struct Settings;
    struct AgentBounds;
}

namespace MWRender
{
    class ActorsPaths
    {
    public:
        ActorsPaths(std::shared_ptr<Render::DebugOverlay> root, bool enabled);
        ~ActorsPaths();

        bool toggle();

        void update(const MWWorld::ConstPtr& actor, const std::deque<Misc::Vec3f>& path,
            const DetourNavigator::AgentBounds& agentBounds, const Misc::Vec3f& start, const Misc::Vec3f& end,
            const DetourNavigator::Settings& settings);

        void remove(const MWWorld::ConstPtr& actor);

        void removeCell(const MWWorld::CellStore* const store);

        void updatePtr(const MWWorld::ConstPtr& old, const MWWorld::ConstPtr& updated);

        void enable();

        void disable();

    private:
        struct Group
        {
            const MWWorld::CellStore* mCell;
            std::shared_ptr<const Render::DebugGeometry> mNode;
        };

        using Groups = std::map<const MWWorld::LiveCellRefBase*, Group>;

        std::shared_ptr<Render::DebugOverlay> mOverlay;
        Groups mGroups;
        bool mEnabled;
    };
}

#endif
