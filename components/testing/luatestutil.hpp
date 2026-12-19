#ifndef NUMIDIUM_TESTING_LUATESTUTIL_H
#define NUMIDIUM_TESTING_LUATESTUTIL_H

#include <components/lua/binding.hpp>

namespace TestingNumidium
{
    inline void runLua(lua_State* lua, std::string_view source, int results = 0)
    {
        LuaUtil::Binding::loadText(lua, source, "test");
        LuaUtil::Binding::call(lua, 0, results);
    }

    template <class T>
    T evalLua(lua_State* lua, std::string_view expression)
    {
        using namespace LuaUtil::Binding;
        StackGuard stack(lua);
        runLua(lua, "return " + std::string(expression), 1);
        if constexpr (std::is_same_v<T, std::string>)
            return std::string(checkString(lua, -1));
        else if constexpr (std::is_same_v<T, bool>)
            return checkBoolean(lua, -1);
        else
            return static_cast<T>(checkNumber(lua, -1));
    }
}
#endif
