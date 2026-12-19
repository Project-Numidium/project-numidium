#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_SETTINGSSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_SETTINGSSERVICE_HPP

#include "../ui.hpp"

namespace LuaV2
{
    void registerSettingsGroup(lua_State* lua);
    void registerSettingsService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
}

#endif
