#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_RENDERSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_RENDERSERVICE_HPP

struct lua_State;

namespace LuaV2
{
    void registerRenderService(lua_State* lua);
    void registerSceneModels(lua_State* lua);
}

#endif
