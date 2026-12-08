#ifndef MWLUA_COLLECTIONBINDINGS_H
#define MWLUA_COLLECTIONBINDINGS_H

#include <cmath>
#include <optional>

#include <components/esm/refid.hpp>
#include <components/lua/binding.hpp>

namespace MWLua
{
    using LuaUtil::Binding::testUserdata;

    inline std::optional<std::size_t> collectionIndex(lua_State* lua, int index, std::size_t size)
    {
        const lua_Number key = LuaUtil::Binding::checkNumber(lua, index);
        if (!(key >= 1 && key <= static_cast<lua_Number>(size)) || std::trunc(key) != key)
            return std::nullopt;
        return static_cast<std::size_t>(key) - 1;
    }

    template <class Store>
    auto findRecord(lua_State* lua, int key, const Store& store) -> decltype(store.at(0))
    {
        if (lua_type(lua, key) == LUA_TNUMBER)
        {
            const auto index = collectionIndex(lua, key, store.getSize());
            return index ? store.at(*index) : nullptr;
        }
        return store.search(ESM::RefId::deserializeText(LuaUtil::Binding::checkString(lua, key)));
    }

    // The collection metatable is on top of the stack.
    inline void setArrayIteration(lua_State* lua)
    {
        lua_getglobal(lua, "ipairsForArray");
        lua_setfield(lua, -2, "__pairs");
        lua_getglobal(lua, "ipairsForArray");
        lua_setfield(lua, -2, "__ipairs");
    }
}

#endif
