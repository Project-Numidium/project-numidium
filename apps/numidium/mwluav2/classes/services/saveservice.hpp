#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_SAVESERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_SAVESERVICE_HPP

struct lua_State;

namespace LuaV2
{
    struct BindingContext;
    void registerSaveService(lua_State* lua, bool nativeCalendar);
    void dispatchSaveCompletion(lua_State* lua, BindingContext& context);
}

#endif
