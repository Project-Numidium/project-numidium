#include "weatherservice.hpp"

#include "combat.hpp"
#include "datatypes/math.hpp"
#include "morrowindrecords.hpp"
#include "recordservice.hpp"
#include "worldbindings.hpp"
#include <luav2/timerules.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        void addServerOperations(lua_State* lua, WorldBindings& view);
    }

    RegistryRef registerWeatherService(Runtime& runtime, WorldBindings& view, Role role)
    {
        RegistryRef step;
        runtime.registerService(role, "WeatherService", [&](lua_State* lua) {
            const int services = lua_gettop(lua) - 1;
            loadText(lua, sWeatherService, "morrowind/weather_service.lua");
            lua_pushvalue(lua, -2);
            lua_newtable(lua);
            for (const char* name : { "WorldService", "PlayerService" })
            {
                lua_getfield(lua, services, name);
                lua_setfield(lua, -2, name);
            }
            MorrowindRecords::pushWeatherProfiles(lua);
            lua_setfield(lua, -2, "Weathers");
            view.push(lua, view.world().find("simulation"));
            lua_setfield(lua, -2, "Clock");
            Math::pushVector3Library(lua);
            lua_setfield(lua, -2, "Vector3");
            loadText(lua, sWeatherSignal, "signal.lua");
            call(lua, 0, 1);
            lua_setfield(lua, -2, "Signal");

            if (role == Role::Server)
                addServerOperations(lua, view);
            call(lua, 2, 1);
            if (role == Role::Server)
                step = RegistryRef(lua, -1);
            lua_pop(lua, 1);
        });
        return step;
    }

    namespace
    {
        void addServerOperations(lua_State* lua, WorldBindings& view)
        {
            loadText(lua, sWeatherRegions, "morrowind/weather_regions.lua");
            lua_setfield(lua, -2, "StartRegions");
            pushActorOperations(lua, view);
            constexpr const RecordType* regions[]{ &MorrowindRecords::Region };
            RecordService::pushCollections(lua, view, regions);
            lua_setfield(lua, -2, "Records");
            lua_getfield(lua, LUA_REGISTRYINDEX, "Numidium.Tes3Defaults");
            lua_getfield(lua, -1, "WeatherHours");
            lua_setfield(lua, -3, "Hours");
            lua_pop(lua, 1);
        }
    }
}
