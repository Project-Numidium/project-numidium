#pragma once
#include "../ui.hpp"

namespace LuaV2
{
    void registerRenderTextureService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
}
