#ifndef OPENMW_MWLUAV2_CLASSES_SERVICES_MENUSERVICE_HPP
#define OPENMW_MWLUAV2_CLASSES_SERVICES_MENUSERVICE_HPP

#include "../ui.hpp"

namespace LuaV2
{
    void registerMenuService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
}

#endif
