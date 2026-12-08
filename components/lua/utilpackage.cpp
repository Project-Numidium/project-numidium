#include "utilpackage.hpp"

#include "binding.hpp"
#include "mathbindings.hpp"
#include "readonly.hpp"

namespace LuaUtil
{
    namespace
    {
        template <class Operation>
        int bitOperation(lua_State* lua)
        {
            using namespace Binding;
            unsigned result = checkInteger<unsigned>(lua, 1);
            for (int index = 2, count = lua_gettop(lua); index <= count; ++index)
                result = Operation{}(result, checkInteger<unsigned>(lua, index));
            lua_pushnumber(lua, result);
            return 1;
        }
    }

    void pushUtilPackage(lua_State* lua)
    {
        using namespace Binding;
        pushMathPackage(lua);
        const int util = lua_gettop(lua);

        lua_getglobal(lua, "loadInternalLib");
        lua_pushliteral(lua, "util");
        call(lua, 1, 1);
        call(lua, 0, 1);
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            lua_pushvalue(lua, -2);
            lua_pushvalue(lua, -2);
            lua_rawset(lua, util);
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);

        setFunction<+[](lua_State* state) -> int {
            if (!lua_istable(state, 1))
                throw std::runtime_error("Expected a Lua table");
            lua_pushvalue(state, 1);
            wrapReadOnly(state);
            return 1;
        }>(lua, "makeReadOnly");
        setFunction<+[](lua_State* state) -> int {
            if (!lua_istable(state, 1))
                throw std::runtime_error("Expected a Lua table");
            lua_pushvalue(state, 1);
            wrapReadOnly(state, true);
            return 1;
        }>(lua, "makeStrictReadOnly");

        lua_getglobal(lua, "bit32");
        if (!lua_isnil(lua, -1))
        {
            for (const auto& [key, value] :
                { std::pair{ "bitOr", "bor" }, { "bitAnd", "band" }, { "bitXor", "bxor" }, { "bitNot", "bnot" } })
            {
                lua_getfield(lua, -1, value);
                lua_setfield(lua, util, key);
            }
            lua_pop(lua, 1);
        }
        else
        {
            lua_pop(lua, 1);
            setFunction<bitOperation<std::bit_or<unsigned>>>(lua, "bitOr");
            setFunction<bitOperation<std::bit_and<unsigned>>>(lua, "bitAnd");
            setFunction<bitOperation<std::bit_xor<unsigned>>>(lua, "bitXor");
            setFunction<+[](lua_State* state) -> int {
                const unsigned result = ~checkInteger<unsigned>(state, 1);
                lua_pushnumber(state, result);
                return 1;
            }>(lua, "bitNot");
        }

        setFunction<+[](lua_State* state) -> int {
            const auto code = checkString(state, 1);
            if (!lua_istable(state, 2))
                throw std::runtime_error("Expected a Lua table");
            loadText(state, code, "");
            lua_newtable(state);
            lua_newtable(state);
            lua_pushvalue(state, 2);
            lua_setfield(state, -2, "__index");
            lua_pushvalue(state, 2);
            lua_setfield(state, -2, "__newindex");
            lua_setmetatable(state, -2);
            lua_setfenv(state, -2);
            return 1;
        }>(lua, "loadCode");
    }
}
