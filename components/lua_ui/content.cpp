#include "content.hpp"
#include <components/lua/luastate.hpp>

namespace LuaUi
{
    void pushContentConstructor(LuaUtil::LuaState& state)
    {
        state.pushInternalLibResult("content");
        lua_State* lua = state.unsafeState();
        if (lua_istable(lua, -1))
        {
            lua_getfield(lua, -1, "new");
            lua_remove(lua, -2);
            if (lua_isfunction(lua, -1))
                return;
        }
        lua_pop(lua, 1);
        throw std::logic_error("Expected content constructor");
    }

    ContentView::ContentView(lua_State* lua, int index)
    {
        if (lua_istable(lua, index) && lua_getmetatable(lua, index))
        {
            lua_pushliteral(lua, "__Content");
            lua_rawget(lua, -2);
            const bool valid = lua_isboolean(lua, -1) && lua_toboolean(lua, -1);
            lua_pop(lua, 2);
            if (valid)
            {
                mTable = LuaUtil::Binding::RegistryRef(lua, index);
                return;
            }
        }
        throw std::domain_error("Invalid UI Content");
    }

    std::size_t ContentView::size(lua_State* lua) const
    {
        mTable.push(lua);
        const auto count = static_cast<std::size_t>(lua_objlen(lua, -1));
        lua_pop(lua, 1);
        return count;
    }

    void ContentView::pushAt(lua_State* lua, std::size_t index) const
    {
        if (index >= size(lua))
            throw std::range_error("Invalid Content index");
        mTable.push(lua);
        lua_pushnumber(lua, static_cast<lua_Number>(index + 1));
        lua_gettable(lua, -2);
        lua_remove(lua, -2);
    }
}
