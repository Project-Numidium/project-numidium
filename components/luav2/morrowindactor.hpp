#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace LuaV2
{
    struct StatValue
    {
        double mBase = 0;
        // Attributes have no skill progress.
        double mProgress = -1;
        bool operator==(const StatValue&) const = default;
    };

    using StatSheet = std::map<std::string, StatValue, std::less<>>;

    struct MorrowindActor
    {
        std::string mFaction;
        std::string mClass;
        std::string mRace;
        int mFactionRank = -1;
        int mBaseDisposition = 0;
        std::uint32_t mServices = 0;
        bool mOffersTravel = false;
        // Only populated on permitted client projections. Movement deltas share the same snapshot.
        std::shared_ptr<const StatSheet> mStats;
        bool operator==(const MorrowindActor&) const = default;
    };
}
