#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_L10NSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_L10NSERVICE_HPP

struct lua_State;

namespace LuaV2
{
    void registerFallbackStrings(lua_State* lua);
    void registerL10nService(lua_State* lua);
}

#endif
