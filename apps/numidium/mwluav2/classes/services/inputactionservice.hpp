#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_INPUTACTIONSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_INPUTACTIONSERVICE_HPP

#include "../ui.hpp"

namespace LuaV2
{
    class PlayerControlService;
    void registerInputActionService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen, PlayerControlService& controls);
}

#endif
