#ifndef NUMIDIUM_COMPONENTS_LUAV2_INVENTORYTYPES_H
#define NUMIDIUM_COMPONENTS_LUAV2_INVENTORYTYPES_H

#include "activationtypes.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace LuaV2
{
    // Loose items can be handled at arm's reach beyond the actor's collision radius.
    // Both cursor placement and pickup measure from the top centre of the actor.
    constexpr float itemReach(float activationDistance, float radius)
    {
        return activationDistance > 0 ? activationDistance + radius : 0.f;
    }

    // Fixed fields from the original save and network codecs. New games register
    // typed stack properties through ItemService instead of extending this layout.
    struct LegacyItemState
    {
        int mCondition = -1;
        float mCharge = -1;
        std::string mSoul;
        std::string mOwner;
        std::string mFaction;
        std::string mScript;
        int mType = -1;
        bool operator==(const LegacyItemState&) const = default;
    };

    struct ItemStack
    {
        std::uint32_t mCount = 1;
        float mWeight = 0;
        std::string mSlot;
        LegacyItemState mLegacy;
        bool operator==(const ItemStack&) const = default;
    };

    enum class InventoryAction : std::uint8_t
    {
        Open,
        Close,
        Transfer,
        TakeAll,
        Pickup,
        Drop,
        Split,
        Merge,
        Equip,
        Unequip,
        Use,
        Create,
        Destroy,
        CheckAccess,
        Craft,
        Read
    };

    struct InventoryRequest
    {
        InventoryAction mAction{};
        std::string mTarget;
        std::string mDestination;
        std::string mSlot;
        std::uint32_t mCount = 1;
        std::uint32_t mRevision = 0;
        std::uint32_t mDestinationRevision = 0;
        std::uint32_t mSequence = 0;
        InteractionFocus mFocus;
    };

    // Record snapshots survive stack splits, consumption and removal of the source reference.
    struct InventoryEntry
    {
        std::string mRecord;
        std::uint32_t mCount;
        // The resulting stack after a take or pickup. Private to the acquiring actor.
        std::string mItem;
        // Authority only. Never serialize private source or destination identities to observers.
        std::string mSourceItem;
        std::string mSource;
        std::string mDestination;
    };

    struct InventoryTransaction
    {
        std::string mActor;
        InventoryAction mAction{};
        std::uint32_t mSequence = 0;
        Physics::Point mPosition{};
        bool mAcquired = false;
        std::vector<InventoryEntry> mItems;
        // SERVER only. Observers must already know this world placement.
        std::string mPlacement;
        // Ordered, server-only snapshots include implicit removals and destroyed stacks.
        struct Assignment
        {
            std::string mActor;
            std::string mItem;
            std::string mRecord;
            InventoryAction mAction;
        };
        std::vector<Assignment> mAssignments;
    };

    struct InventoryResult
    {
        std::uint32_t mSequence;
        bool mApplied;
    };
}
#endif
