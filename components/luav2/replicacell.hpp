#ifndef NUMIDIUM_COMPONENTS_LUAV2_REPLICACELL_HPP
#define NUMIDIUM_COMPONENTS_LUAV2_REPLICACELL_HPP

#include "world.hpp"

#include <algorithm>
#include <limits>
#include <span>

namespace LuaV2
{
    // A frame-local view. Cell IDs are borrowed from the client scene, never from a temporary snapshot.
    struct ReplicaCell
    {
        std::string_view mId;
        double mWaterLevel = -std::numeric_limits<double>::infinity();

        ReplicaCell(const World& replica, std::string_view id)
            : mId(id)
        {
            if (const auto cell = replica.find(id))
            {
                const auto& attributes = cell->mState.mAttributes;
                if (const auto it = attributes.find("WaterLevel"); it != attributes.end())
                    if (const auto* level = std::get_if<double>(&it->second))
                        mWaterLevel = *level;
            }
        }

        static const ReplicaCell* forActor(std::span<const ReplicaCell> cells, const ObjectState& actor)
        {
            const auto disabled = actor.mAttributes.find("Disabled");
            if (disabled != actor.mAttributes.end() && disabled->second == Value(true))
                return nullptr;
            const auto it = std::ranges::find(cells, actor.mParent, &ReplicaCell::mId);
            return it == cells.end() ? nullptr : &*it;
        }
    };
}

#endif
