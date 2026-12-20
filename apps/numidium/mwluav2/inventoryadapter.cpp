#include "inventoryadapter.hpp"

#include "../mwbase/environment.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/manualref.hpp"

#include <algorithm>

namespace LuaV2
{
    namespace
    {
        using MWWorld::Ptr;
        constexpr std::string_view slots[] = { "Helmet", "Cuirass", "Greaves", "LeftPauldron", "RightPauldron",
            "LeftGauntlet", "RightGauntlet", "Boots", "Shirt", "Pants", "Skirt", "Robe", "LeftRing", "RightRing",
            "Amulet", "Belt", "CarriedRight", "CarriedLeft", "Ammunition" };
        static_assert(std::size(slots) == MWWorld::InventoryStore::Slots);

    }

    std::string_view equipmentSlotName(int index)
    {
        return index >= 0 && index < MWWorld::InventoryStore::Slots ? slots[index] : std::string_view{};
    }

    void applyAppearance(const Ptr& actor, const ObjectState& gear, bool resident)
    {
        // These copies are local to the network scene. Only the server decides what is equipped.
        auto& store = actor.getClass().getInventoryStore(actor);
        const auto& env = MWBase::Environment::get();
        for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
        {
            const auto desired = gear.mSlots.find(std::string(slots[slot]));
            // The server may only have selected combat gear. Keep the resident's existing outfit.
            if (resident && desired == gear.mSlots.end() && slots[slot] != "CarriedRight"
                && slots[slot] != "CarriedLeft" && slots[slot] != "Ammunition")
                continue;
            const auto current = store.getSlot(slot);
            if (current != store.end())
            {
                if (desired != gear.mSlots.end()
                    && "record:" + current->getCellRef().getRefId().serializeText() == desired->second)
                    continue;
                const auto ptr = *current;
                store.remove(ptr, 1, false);
            }
            if (desired == gear.mSlots.end() || !desired->second.starts_with("record:"))
                continue;
            const auto id = ESM::RefId::deserializeText(desired->second.substr(7));
            const MWWorld::ManualRef ref(*env.getESMStore(), id);
            const auto& ptr = ref.getPtr();
            const auto allowed = ptr.getClass().getEquipmentSlots(ptr).first;
            if (std::ranges::find(allowed, slot) != allowed.end())
                store.equip(slot, store.add(ptr, 1, false));
        }
    }
}
