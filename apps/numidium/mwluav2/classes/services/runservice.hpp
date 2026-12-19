#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_RUNSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_RUNSERVICE_HPP

#include "../ui.hpp"

namespace LuaV2
{
    class RuntimeSignal;
    void registerEvents(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
    void registerRunService(lua_State* lua, int numidium, RuntimeSignal& stopping,
        const std::shared_ptr<UiRuntime::Screen>& screen, bool multiplayer);
}

#endif
