#pragma once

#include <components/esm/refid.hpp>
#include <components/luav2/interaction.hpp>

struct lua_State;
namespace MWWorld
{
    class ESMStore;
}

namespace LuaV2
{
    // Leaves the review table on the stack. Spell records use the same binding as the birthsign list.
    std::vector<ESM::RefId> pushCharacterReview(lua_State* lua, const MWWorld::ESMStore& store, const Attributes& data);
}
