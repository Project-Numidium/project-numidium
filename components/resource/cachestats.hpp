#ifndef NUMIDIUM_COMPONENTS_RESOURCE_CACHESATS
#define NUMIDIUM_COMPONENTS_RESOURCE_CACHESATS

#include <components/misc/framestats.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Resource
{
    struct CacheStats
    {
        std::size_t mSize = 0;
        std::size_t mGet = 0;
        std::size_t mHit = 0;
        std::size_t mExpired = 0;
    };

    void addCacheStatsAttibutes(std::string_view prefix, std::vector<std::string>& out);

    void reportStats(std::string_view prefix, unsigned frameNumber, const CacheStats& src, Misc::FrameStats& dst);
}

#endif
