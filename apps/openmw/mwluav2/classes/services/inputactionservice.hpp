#ifndef OPENMW_MWLUAV2_CLASSES_SERVICES_INPUTACTIONSERVICE_HPP
#define OPENMW_MWLUAV2_CLASSES_SERVICES_INPUTACTIONSERVICE_HPP

#include "../ui.hpp"

namespace LuaV2
{
    void registerInputActionService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
}

#endif
