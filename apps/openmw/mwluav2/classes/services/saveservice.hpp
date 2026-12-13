#ifndef OPENMW_MWLUAV2_CLASSES_SERVICES_SAVESERVICE_HPP
#define OPENMW_MWLUAV2_CLASSES_SERVICES_SAVESERVICE_HPP

#include <memory>

#include "../ui.hpp"

struct lua_State;

namespace LuaV2
{
    void registerSaveBindings(lua_State* lua);
    struct BindingContext;
    void registerSaveService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
    void dispatchSaveCompletion(lua_State* lua, BindingContext& context);
}

#endif
