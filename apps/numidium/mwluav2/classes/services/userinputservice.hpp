#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_USERINPUTSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_USERINPUTSERVICE_HPP

#include "../ui.hpp"
#include "userinput.hpp"

#include <string_view>

namespace LuaV2
{
    void registerUserInputService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen, UserInput& input);
    int pushLastDevice(lua_State* lua, const UserInput& input);
    void pushInputEvent(lua_State* lua, const InputEvent& event);
    void pushInputEvent(lua_State* lua, const InputEvent& event, const std::optional<InputCoordinates>& coordinates,
        std::string_view kind);
}

#endif
