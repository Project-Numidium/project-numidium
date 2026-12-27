#ifndef NUMIDIUM_COMPONENTS_ESM4_MODEL_HPP
#define NUMIDIUM_COMPONENTS_ESM4_MODEL_HPP

#include <string_view>

#include <components/misc/strings/algorithm.hpp>

namespace ESM4
{
    // Unflagged editor models must be excluded from both rendering and collision.
    inline bool isMarkerModel(std::string_view model)
    {
        return Misc::StringUtils::ciStartsWith(model, "marker");
    }

    inline bool isLodModel(std::string_view model)
    {
        return Misc::StringUtils::ciEndsWith(model, "lod.nif");
    }
}

#endif
