#include "context.hpp"

namespace OBScript
{
    using namespace LuaUtil::Binding;

    namespace
    {
        void execute(lua_State* lua, int block, int depth)
        {
            const int failed = field(lua, 2, "Failed");
            if (lua_istable(lua, failed))
            {
                lua_pushvalue(lua, block);
                lua_rawget(lua, failed);
                if (lua_toboolean(lua, -1))
                    return;
            }
            const int previous = field(lua, 1, "Block");
            const int owner = field(lua, 1, "Owner");
            lua_pushvalue(lua, block);
            lua_setfield(lua, 1, "Block");
            lua_pushvalue(lua, 2);
            lua_setfield(lua, 1, "Owner");
            lua_pushinteger(lua, depth + 1);
            lua_setfield(lua, 1, "Depth");
            lua_getfield(lua, block, "Run");
            lua_pushvalue(lua, 1);
            lua_pushvalue(lua, 2);
            lua_getfield(lua, block, "Refs");
            if (lua_pcall(lua, 3, 0, 0) != 0)
            {
                const char* error = lua_tostring(lua, -1);
                report(lua, std::format("execution failed {}", error ? error : "unknown error"));
                if (!lua_istable(lua, failed))
                {
                    lua_newtable(lua);
                    lua_setfield(lua, 2, "Failed");
                }
                const int failures = field(lua, 2, "Failed");
                lua_pushvalue(lua, block);
                lua_pushboolean(lua, true);
                lua_rawset(lua, failures);
            }
            lua_pushvalue(lua, previous);
            lua_setfield(lua, 1, "Block");
            lua_pushvalue(lua, owner);
            lua_setfield(lua, 1, "Owner");
            lua_pushinteger(lua, depth);
            lua_setfield(lua, 1, "Depth");
            lua_pushnil(lua);
            lua_setfield(lua, 1, "Assignment");
        }
    }

    int dispatch(lua_State* lua)
    {
        // Receiver, instance, event, optional filter, fragment source and stage.
        lua_settop(lua, 7);
        luaL_checkstack(lua, 32, "OBScript event");
        const int depth = lua_tointeger(lua, field(lua, 1, "Depth"));
        if (depth >= 12)
        {
            report(lua, "event recursion limit reached");
            return 0;
        }
        if (!lua_isnil(lua, 5))
            loadPrograms(lua, 5);
        else
            lua_getfield(lua, 2, "Code");
        const int blocks = lua_gettop(lua);
        if (!lua_istable(lua, blocks))
            return 0;
        for (int i = 1; i <= lua_objlen(lua, blocks); ++i)
        {
            StackGuard guard(lua);
            lua_rawgeti(lua, blocks, i);
            const int block = lua_gettop(lua);
            if (!lua_rawequal(lua, field(lua, block, "Event"), 3))
                continue;
            if (lua_getfield(lua, block, "Filter") != LUA_TNIL && !lua_rawequal(lua, -1, 4))
                continue;
            // A preselected journal entry has already passed its conditions.
            // Rechecking a random predicate here can separate text from its result.
            if (!lua_isnil(lua, 7))
            {
                if (!lua_rawequal(lua, field(lua, block, "Entry"), 7)
                    || !lua_rawequal(lua, field(lua, block, "Stage"), 6))
                    continue;
            }
            else if (!lua_isnil(lua, 6))
            {
                if (!lua_rawequal(lua, field(lua, block, "Stage"), 6))
                    continue;
                method(lua, 1, "Matches");
                lua_pushvalue(lua, 5);
                lua_pushvalue(lua, 2);
                lua_getfield(lua, block, "Entry");
                call(lua, 4, 1);
                if (!lua_toboolean(lua, -1))
                    continue;
            }
            execute(lua, block, depth);
        }
        return 0;
    }

    int step(lua_State* lua)
    {
        lua_pushvalue(lua, 2);
        lua_setfield(lua, 1, "Delta");
        lua_pushvalue(lua, 3);
        lua_setfield(lua, 1, "Player");
        const int instances = field(lua, 1, "Instances");
        const int count = lua_objlen(lua, instances);
        for (int i = 1; i <= count; ++i)
        {
            StackGuard guard(lua);
            lua_rawgeti(lua, instances, i);
            const int instance = lua_gettop(lua);
            if (lua_toboolean(lua, field(lua, instance, "Suspended")))
                continue;
            double elapsed = lua_tonumber(lua, 2);
            const double interval = lua_tonumber(lua, field(lua, instance, "Interval"));
            if (interval > 0)
            {
                elapsed += lua_tonumber(lua, field(lua, instance, "Elapsed"));
                lua_pushnumber(lua, elapsed < interval ? elapsed : 0);
                lua_setfield(lua, instance, "Elapsed");
                if (elapsed < interval)
                    continue;
            }
            lua_pushnumber(lua, elapsed);
            lua_setfield(lua, 1, "Delta");
            // The game may supply the player carrying this script instance.
            const bool scoped = lua_getfield(lua, instance, "PlayerContext") != LUA_TNIL;
            if (scoped)
                lua_setfield(lua, 1, "Player");
            method(lua, 1, "Dispatch");
            lua_pushvalue(lua, instance);
            lua_pushinteger(lua, 0);
            call(lua, 3, 0);
            if (scoped)
            {
                lua_pushvalue(lua, 3);
                lua_setfield(lua, 1, "Player");
            }
        }
        lua_pushvalue(lua, 2);
        lua_setfield(lua, 1, "Delta");
        // Drain only this tick's results. A result can enqueue more work.
        const int results = field(lua, 1, "Results");
        lua_newtable(lua);
        lua_setfield(lua, 1, "Results");
        for (int i = 1; i <= lua_objlen(lua, results); ++i)
        {
            StackGuard guard(lua);
            lua_rawgeti(lua, results, i);
            const int result = lua_gettop(lua);
            method(lua, 1, "Dispatch");
            lua_getfield(lua, result, "Owner");
            lua_pushinteger(lua, -1);
            lua_pushnil(lua);
            lua_getfield(lua, result, "Info");
            call(lua, 5, 0);
        }
        return 0;
    }
}
