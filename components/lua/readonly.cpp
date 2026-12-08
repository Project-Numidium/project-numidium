#include "readonly.hpp"

#include "binding.hpp"

namespace LuaUtil
{
    void wrapReadOnly(lua_State* lua, bool strictIndex)
    {
        if (!lua_checkstack(lua, 4))
            throw std::runtime_error("not enough Lua stack space to wrap a read-only table");
        const int table = lua_gettop(lua);
        lua_createtable(lua, 0, 6);
        lua_pushvalue(lua, table);
        lua_setfield(lua, -2, "t");

        if (strictIndex)
        {
            lua_getglobal(lua, "createStrictIndexFn");
            lua_pushvalue(lua, table);
            Binding::call(lua, 1, 1);
        }
        else
            lua_pushvalue(lua, table);
        lua_setfield(lua, -2, "__index");

        lua_getglobal(lua, "pairsForReadOnly");
        lua_setfield(lua, -2, "__pairs");
        lua_getglobal(lua, "ipairsForReadOnly");
        lua_setfield(lua, -2, "__ipairs");
        lua_getglobal(lua, "lenForReadOnly");
        lua_setfield(lua, -2, "__len");
        lua_pushliteral(lua, "ReadOnlyTable");
        lua_setfield(lua, -2, "__type");

        lua_newuserdata(lua, 0);
        lua_insert(lua, -2);
        lua_setmetatable(lua, -2);
        lua_remove(lua, table);
    }
}
