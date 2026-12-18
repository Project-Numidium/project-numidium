#pragma once
#include "../ui.hpp"

namespace ESM
{
    struct NPC;
}

namespace LuaV2
{
    class Runtime;
    bool isValidAppearance(const ESM::NPC& npc);
    void registerMorrowindCharacterService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen, Runtime& scope);
}
