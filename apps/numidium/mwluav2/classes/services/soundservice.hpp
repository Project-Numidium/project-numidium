#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_SOUNDSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_SOUNDSERVICE_HPP

struct lua_State;

namespace LuaV2
{
    void registerSpatialSound(lua_State* lua);
    void registerSoundService(lua_State* lua);
}

#endif
