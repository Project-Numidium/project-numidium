#pragma once

#include <components/lua/binding.hpp>

#include <initializer_list>

namespace LuaV2
{
    // Project registered services only. The last two tables are the destination and the service registry.
    inline void publishGameServices(lua_State* lua)
    {
        struct Service
        {
            const char* mKey;
            const char* mName = nullptr;
            bool mScopedOnly = false;
        };
        const auto publish = [&](const char* name, std::initializer_list<Service> fields) {
            lua_newtable(lua);
            bool populated = false;
            for (const auto& field : fields)
            {
                if (lua_getfield(lua, -2, field.mKey) == LUA_TNIL)
                    lua_pop(lua, 1);
                else
                {
                    lua_setfield(lua, -2, field.mName ? field.mName : field.mKey);
                    // New services have no legacy public name. Consume their private registration key.
                    if (field.mScopedOnly)
                    {
                        lua_pushnil(lua);
                        lua_setfield(lua, -3, field.mKey);
                    }
                    populated = true;
                }
            }
            if (populated)
            {
                lua_setreadonly(lua, -1, true);
                lua_setfield(lua, -3, name);
            }
            else
                lua_pop(lua, 1);
        };
        publish("OblivionServices", { { "OBScriptService" } });
        publish("MorrowindServices", { { "MWScriptService" }, { "MorrowindCharacterService", "CharacterService" },
            { "CombatService" }, { "WeatherService" }, { "CommandService" },
            { "MorrowindActorService", "ActorService", true }, { "InventoryViewService" },
            { "InteractionService" }, { "InteractionViewService" }, { "MapService" } });
    }
}
