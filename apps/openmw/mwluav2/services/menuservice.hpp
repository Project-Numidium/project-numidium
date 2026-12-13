#ifndef OPENMW_MWLUAV2_SERVICES_MENUSERVICE_HPP
#define OPENMW_MWLUAV2_SERVICES_MENUSERVICE_HPP

#include "../objects/ui.hpp"

namespace LuaV2
{
    void registerMenuService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
}

#endif
