#pragma once
#include "../mwworld/ptr.hpp"
#include <components/luav2/world.hpp>

namespace LuaV2
{
    std::string_view equipmentSlotName(int index);
    void applyAppearance(const MWWorld::Ptr& actor, const ObjectState& gear, bool resident = false);
}
