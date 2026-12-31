#include "runtime.hpp"
#include "context.hpp"

namespace OBScript
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int registerCommand(lua_State* lua)
        {
            const auto op = checkNumber(lua, 2);
            luaL_checktype(lua, 3, LUA_TFUNCTION);
            if (op < 0x1000 || op > 0xffff || op != std::trunc(op))
                throw std::invalid_argument("Invalid OBScript opcode");
            const int code = static_cast<int>(op);
            lua_rawgeti(lua, lua_upvalueindex(1), code);
            if (!lua_isnil(lua, -1))
                throw std::invalid_argument(std::format("Duplicate OBScript command 0x{:04X}", code));
            lua_pushvalue(lua, 3);
            lua_rawseti(lua, lua_upvalueindex(1), code);
            return 0;
        }
    }

    void registerService(lua_State* lua)
    {
        lua_newtable(lua);
        lua_pushvalue(lua, -1);
        lua_rawsetfield(lua, LUA_REGISTRYINDEX, "Numidium.OBScript.Commands");
        setFunction<registerCommand>(lua, "RegisterCommand", 1);
    }

    void pushContext(lua_State* lua)
    {
        lua_newtable(lua);
        for (const auto* name : { "Programs", "Instances", "Locals", "Warnings", "Results" })
        {
            lua_newtable(lua);
            lua_setfield(lua, -2, name);
        }
        lua_newtable(lua);
        for (int code : { -1, 0, 1, 2, 8, 10, 16, 20, 24, 25 })
        {
            lua_pushinteger(lua, code);
            lua_setfield(lua, -2, eventName(code));
        }
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "Event");
        setFunction<attach>(lua, "Attach");
        setFunction<dispatch>(lua, "Dispatch");
        setFunction<step>(lua, "Step");
        setFunction<readLocal>(lua, "Read");
        setFunction<writeLocal>(lua, "Write");
        setFunction<warn>(lua, "Warn");
        lua_rawgetfield(lua, LUA_REGISTRYINDEX, "Numidium.OBScript.Commands");
        setFunction<command>(lua, "Command", 1);
    }
}
