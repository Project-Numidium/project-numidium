#pragma once

#include "tes4registry.hpp"

#include <vector>

namespace OBScript
{
    struct EventHeader
    {
        std::string_view mName;
        unsigned mFilter;
    };

    std::vector<EventHeader> eventHeaders(std::string_view bytes);

    struct Signature
    {
        unsigned mFormOperands = 0;
        bool mLeadingEnum = false;
    };

    constexpr Signature signature(unsigned function)
    {
        const auto* fn = TES4::find(function);
        if (!fn)
            return {};
        const auto first = fn->mParameters.substr(0, fn->mParameters.find(','));
        return { fn->mConditionForms < 0 ? 0u : static_cast<unsigned>(fn->mConditionForms),
            first == "ActorValue" || first == "Sex" || first == "AnimationGroup" };
    }
}
