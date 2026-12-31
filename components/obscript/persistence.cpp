#include "context.hpp"

namespace OBScript
{
    using namespace LuaUtil::Binding;

    namespace
    {
        void page(lua_State* lua, const char* operation, const char* id)
        {
            const int pages = field(lua, 1, "Pages");
            method(lua, pages, operation);
            lua_pushstring(lua, "World");
            lua_pushnil(lua);
            lua_pushstring(lua, "OBScript");
            lua_pushstring(lua, id);
        }

        int worldLocals(lua_State* lua, const char* id)
        {
            const int cache = field(lua, 1, "Locals");
            if (lua_getfield(lua, cache, id) != LUA_TTABLE)
            {
                page(lua, "Get", id);
                call(lua, 5, 1);
                if (lua_isnil(lua, -1))
                    lua_newtable(lua);
                lua_pushvalue(lua, -1);
                lua_setfield(lua, cache, id);
            }
            return lua_gettop(lua);
        }
    }

    int readLocal(lua_State* lua)
    {
        const auto id = textField(lua, 2, "Id");
        const auto slot = std::to_string(luaL_checkinteger(lua, 3));
        // Private dialogue fragments overlay, but never overwrite, shared state.
        if (lua_getfield(lua, 1, "Dialogue") == LUA_TTABLE && lua_getfield(lua, -1, id.c_str()) == LUA_TTABLE
            && lua_getfield(lua, -1, slot.c_str()) == LUA_TNUMBER)
            return 1;
        const int values = worldLocals(lua, id.c_str());
        if (lua_getfield(lua, values, slot.c_str()) != LUA_TNUMBER)
            lua_pushnumber(lua, 0);
        return 1;
    }

    int writeLocal(lua_State* lua)
    {
        const auto id = textField(lua, 2, "Id");
        const auto slot = std::to_string(luaL_checkinteger(lua, 3));
        const double value = checkNumber(lua, 4);
        const int overlay = field(lua, 1, "Dialogue");
        if (lua_istable(lua, overlay))
        {
            if (lua_getfield(lua, overlay, id.c_str()) != LUA_TTABLE)
            {
                lua_newtable(lua);
                lua_pushvalue(lua, -1);
                lua_setfield(lua, overlay, id.c_str());
            }
            lua_pushnumber(lua, value);
            lua_setfield(lua, -2, slot.c_str());
            return 0;
        }
        if (lua_getfield(lua, 1, "OnAssignment") == LUA_TFUNCTION)
        {
            for (int i = 1; i <= 4; ++i)
                lua_pushvalue(lua, i);
            call(lua, 4, 0);
        }
        const int values = worldLocals(lua, id.c_str());
        lua_getfield(lua, values, slot.c_str());
        if (lua_tonumber(lua, -1) != value)
        {
            lua_pushnumber(lua, value);
            lua_setfield(lua, values, slot.c_str());
            page(lua, "Set", id.c_str());
            lua_pushvalue(lua, values);
            call(lua, 6, 0);
        }
        return 0;
    }
}
