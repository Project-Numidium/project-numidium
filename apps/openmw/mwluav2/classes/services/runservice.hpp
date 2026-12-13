#ifndef OPENMW_MWLUAV2_CLASSES_SERVICES_RUNSERVICE_HPP
#define OPENMW_MWLUAV2_CLASSES_SERVICES_RUNSERVICE_HPP

#include "../ui.hpp"

namespace LuaV2
{
    void registerEvents(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
    void registerRunService(lua_State* lua, int openmw);
}

#endif
