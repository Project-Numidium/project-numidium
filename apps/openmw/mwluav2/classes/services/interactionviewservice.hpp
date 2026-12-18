#pragma once

struct lua_State;

namespace LuaV2
{
    class UiRuntime;
    void registerInteractionViewService(lua_State* lua, UiRuntime& ui);
}
