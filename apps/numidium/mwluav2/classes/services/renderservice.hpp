#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_RENDERSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_RENDERSERVICE_HPP

struct lua_State;

namespace Render
{
    struct LightingProfile;
}

namespace LuaV2
{
    void registerLightingService(lua_State* lua, Render::LightingProfile& profile);
    void registerRenderService(lua_State* lua);
    void registerSceneModels(lua_State* lua);
}

#endif
