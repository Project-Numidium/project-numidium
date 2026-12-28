#ifndef NUMIDIUM_COMPONENTS_LUAV2_ACTIVATIONTYPES_H
#define NUMIDIUM_COMPONENTS_LUAV2_ACTIVATIONTYPES_H

#include <components/physics/query.hpp>
#include <cstdint>
#include <string>
#include <string_view>

namespace LuaV2
{
    class ActivationService;

    struct InteractionFocus
    {
        std::uint32_t mMovement = 0;
        std::optional<Physics::Point> mHit;
    };

    struct ActivationIntent
    {
        std::string mTarget;
        std::optional<Physics::Point> mHit;
    };

    enum class ActivationFailure : std::uint8_t
    {
        None,
        Unavailable,
        Busy,
        Stale,
        Controls,
        Interaction,
        Permission,
        Reach,
        Rules,
        Travel,
        InvalidAction,
        Locked,
        Progression
    };

    constexpr std::string_view failureName(ActivationFailure reason)
    {
        constexpr std::string_view names[] = { "", "Unavailable", "Busy", "Stale", "Controls", "Interaction",
            "Permission", "Reach", "Rules", "Travel", "InvalidAction", "Locked", "Progression" };
        return names[static_cast<unsigned>(reason)];
    }

    enum class ActivationDecision : std::uint8_t
    {
        Reject,
        Handled,
        Standard,
    };
}

#endif
