#include "renderservice.hpp"

#include <components/lua/binding.hpp>
#include <components/luav2/datatypes/math.hpp>
#include <components/sceneutil/viewportprojection.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/settings/values.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwrender/camera.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int supportsClusteredLighting(lua_State* state);
        int usesDistantTerrain(lua_State* state);
        int worldPointFromViewport(lua_State* lua);
        int viewportPointFromWorld(lua_State* lua);
    }

    void registerRenderService(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<supportsClusteredLighting>(lua, "SupportsClusteredLighting");
        setFunction<usesDistantTerrain>(lua, "UsesDistantTerrain");
        setFunction<worldPointFromViewport>(lua, "WorldPointFromViewport");
        setFunction<viewportPointFromWorld>(lua, "ViewportPointFromWorld");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "RenderService");
    }

    namespace
    {
        int worldPointFromViewport(lua_State* lua)
        {
            const auto* camera = MWBase::Environment::get().getWorld()->getCamera();
            const double x = Math::number(lua, 2);
            const double y = Math::number(lua, 3);
            std::optional<double> depth;
            if (!lua_isnoneornil(lua, 4))
                depth = Math::number(lua, 4);
            if (camera)
            {
                const auto point = SceneUtil::worldPointFromViewport(
                    camera->getViewMatrix(), camera->getProjectionMatrix(), x, y, depth);
                if (point)
                    return Math::push(lua, Math::Vector3(point->x(), point->y(), point->z()));
            }
            lua_pushnil(lua);
            return 1;
        }

        int viewportPointFromWorld(lua_State* lua)
        {
            const auto* camera = MWBase::Environment::get().getWorld()->getCamera();
            const auto& point = Math::read<Math::Vector3>(lua, 2);
            if (camera)
            {
                const auto pixel = SceneUtil::viewportPointFromWorld(
                    camera->getViewMatrix(), camera->getProjectionMatrix(), { point.x, point.y, point.z });
                if (pixel)
                    return Math::push(lua, Math::Vector2(pixel->x(), pixel->y()));
            }
            lua_pushnil(lua);
            return 1;
        }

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
