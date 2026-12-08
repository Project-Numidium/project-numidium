#include "debugbindings.hpp"

#include <cmath>
#include <limits>

#include <components/lua/binding.hpp>
#include <components/lua/readonly.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/shader/shadermanager.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwinput/actions.hpp"
#include "../mwrender/postprocessor.hpp"
#include "../mwrender/renderingmanager.hpp"

#include "luamanagerimp.hpp"

namespace MWLua
{
    namespace
    {
        auto& world()
        {
            return *MWBase::Environment::get().getWorld();
        }

        auto& mechanics()
        {
            return *MWBase::Environment::get().getMechanicsManager();
        }

        LuaManager& manager(lua_State* lua)
        {
            return *static_cast<LuaManager*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        int checkInt(lua_State* lua)
        {
            const auto number = LuaUtil::Binding::checkNumber(lua, 1);
            if (!(number >= std::numeric_limits<int>::min() && number <= std::numeric_limits<int>::max())
                || std::trunc(number) != number)
                throw std::runtime_error("Expected an integer");
            return static_cast<int>(number);
        }

        template <class Enum>
        void setEnum(lua_State* lua, const char* name, Enum value)
        {
            lua_pushinteger(lua, static_cast<int>(value));
            lua_setfield(lua, -2, name);
        }
    }

    void pushDebugPackage(lua_State* lua, LuaManager& luaManager)
    {
        using LuaUtil::Binding::setFunction;
        lua_createtable(lua, 0, 17);
        const auto withManager = [&]<int (*Function)(lua_State*)>(const char* name) {
            lua_pushlightuserdata(lua, &luaManager);
            setFunction<Function>(lua, name, 1);
        };

        lua_createtable(lua, 0, 8);
        setEnum(lua, "CollisionDebug", MWRender::Render_CollisionDebug);
        setEnum(lua, "Wireframe", MWRender::Render_Wireframe);
        setEnum(lua, "Pathgrid", MWRender::Render_Pathgrid);
        setEnum(lua, "Water", MWRender::Render_Water);
        setEnum(lua, "Scene", MWRender::Render_Scene);
        setEnum(lua, "NavMesh", MWRender::Render_NavMesh);
        setEnum(lua, "ActorsPaths", MWRender::Render_ActorsPaths);
        setEnum(lua, "RecastMesh", MWRender::Render_RecastMesh);
        LuaUtil::wrapReadOnly(lua, true);
        lua_setfield(lua, -2, "RENDER_MODE");

        withManager.operator()<+[](lua_State* state) -> int {
            const auto value = static_cast<MWRender::RenderMode>(checkInt(state));
            manager(state).addAction([value] { world().toggleRenderMode(value); });
            return 0;
        }>("toggleRenderMode");
        setFunction<+[](lua_State*) -> int {
            world().toggleGodMode();
            return 0;
        }>(lua, "toggleGodMode");
        setFunction<+[](lua_State* state) -> int {
            lua_pushboolean(state, world().getGodModeState());
            return 1;
        }>(lua, "isGodMode");
        setFunction<+[](lua_State*) -> int {
            mechanics().toggleAI();
            return 0;
        }>(lua, "toggleAI");
        setFunction<+[](lua_State* state) -> int {
            lua_pushboolean(state, mechanics().isAIActive());
            return 1;
        }>(lua, "isAIEnabled");
        setFunction<+[](lua_State*) -> int {
            world().toggleCollisionMode();
            return 0;
        }>(lua, "toggleCollision");
        setFunction<+[](lua_State* state) -> int {
            lua_pushboolean(state, world().isActorCollisionEnabled(world().getPlayerPtr()));
            return 1;
        }>(lua, "isCollisionEnabled");
        setFunction<+[](lua_State*) -> int {
            world().toggleScripts();
            return 0;
        }>(lua, "toggleMWScript");
        setFunction<+[](lua_State* state) -> int {
            lua_pushboolean(state, world().getScriptsEnabled());
            return 1;
        }>(lua, "isMWScriptEnabled");
        setFunction<+[](lua_State*) -> int {
            MWBase::Environment::get().getLuaManager()->reloadAllScripts();
            return 0;
        }>(lua, "reloadLua");
        withManager.operator()<+[](lua_State* state) -> int {
            // Use the screenshot key action on the main thread.
            manager(state).addAction(
                [] { MWBase::Environment::get().getInputManager()->executeAction(MWInput::A_Screenshot); });
            return 0;
        }>("takeScreenshot");

        lua_createtable(lua, 0, 2);
        setEnum(lua, "AreaType", Settings::NavMeshRenderMode::AreaType);
        setEnum(lua, "UpdateFrequency", Settings::NavMeshRenderMode::UpdateFrequency);
        LuaUtil::wrapReadOnly(lua, true);
        lua_setfield(lua, -2, "NAV_MESH_RENDER_MODE");

        withManager.operator()<+[](lua_State* state) -> int {
            const auto value = static_cast<Settings::NavMeshRenderMode>(checkInt(state));
            manager(state).addAction([value] { world().getRenderingManager()->setNavMeshMode(value); });
            return 0;
        }>("setNavMeshRenderMode");
        withManager.operator()<+[](lua_State* state) -> int {
            manager(state).addAction([] {
                world()
                    .getRenderingManager()
                    ->getResourceSystem()
                    ->getSceneManager()
                    ->getShaderManager()
                    .triggerShaderReload();
                world().getPostProcessor()->triggerShaderReload();
            });
            return 0;
        }>("triggerShaderReload");
        withManager.operator()<+[](lua_State* state) -> int {
            if (!lua_isboolean(state, 1))
                throw std::runtime_error("Expected a boolean");
            const bool value = lua_toboolean(state, 1);
            manager(state).addAction([value] {
                world()
                    .getRenderingManager()
                    ->getResourceSystem()
                    ->getSceneManager()
                    ->getShaderManager()
                    .setHotReloadEnabled(value);
                world().getPostProcessor()->mEnableLiveReload = value;
            });
            return 0;
        }>("setShaderHotReloadEnabled");
        LuaUtil::wrapReadOnly(lua);
    }
}
