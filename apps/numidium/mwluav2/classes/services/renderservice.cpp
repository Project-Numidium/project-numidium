#include "renderservice.hpp"

#include <components/lua/binding.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/settings/values.hpp>

#include "../../../mwbase/environment.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int supportsClusteredLighting(lua_State* state);
        int usesDistantTerrain(lua_State* state);
    }

    void registerRenderService(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<supportsClusteredLighting>(lua, "SupportsClusteredLighting");
        setFunction<usesDistantTerrain>(lua, "UsesDistantTerrain");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "RenderService");
    }

    namespace
    {
        int supportsClusteredLighting(lua_State* state)
        {
            lua_pushboolean(state,
                MWBase::Environment::get().getResourceSystem()->getSceneManager()->isClusteredLightingSupported());
            return 1;
        }

        int usesDistantTerrain(lua_State* state)
        {
            lua_pushboolean(state, Settings::terrain().mDistantTerrain);
            return 1;
        }
    }
}
