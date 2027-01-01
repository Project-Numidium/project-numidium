#include "tes4registry.hpp"
#include "runtime.hpp"
#include "context.hpp"

namespace OBScript
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getFunction(lua_State* lua)
        {
            const TES4::Function* fn = nullptr;
            if (lua_type(lua, 2) == LUA_TSTRING)
                fn = TES4::find(checkString(lua, 2));
            else
            {
                const auto id = checkNumber(lua, 2);
                if (id >= 0 && id < std::size(TES4::functions) && id == std::trunc(id))
                    fn = TES4::find(static_cast<unsigned>(id));
            }
            if (!fn)
                return 0;
            lua_newtable(lua);
            lua_pushinteger(lua, fn->mId);
            lua_setfield(lua, -2, "FunctionId");
            lua_pushinteger(lua, TES4::opcodeBase + fn->mId);
            lua_setfield(lua, -2, "Opcode");
            pushString(lua, fn->mName);
            lua_setfield(lua, -2, "Name");
            pushString(lua, fn->mAlias);
            lua_setfield(lua, -2, "Alias");
            pushString(lua, TES4::resultType(*fn));
            lua_setfield(lua, -2, "ResultType");
            pushString(lua, fn->mParameters);
            lua_setfield(lua, -2, "Parameters");
            lua_pushboolean(lua, fn->mReference);
            lua_setfield(lua, -2, "IsReference");
            lua_pushboolean(lua, fn->mConditionForms >= 0);
            lua_setfield(lua, -2, "IsCondition");
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int registerCommand(lua_State* lua)
        {
            double op;
            if (lua_type(lua, 2) == LUA_TSTRING)
            {
                const auto name = checkString(lua, 2);
                const auto* fn = TES4::find(name);
                if (!fn)
                    throw std::invalid_argument(std::format("Unknown TES4 command {}", name));
                op = TES4::opcodeBase + fn->mId;
            }
            else
                op = checkNumber(lua, 2);
            luaL_checktype(lua, 3, LUA_TFUNCTION);
            if (!std::isfinite(op) || op < 0x1000 || op > 0xffff || op != std::trunc(op))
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
        setFunction<getFunction>(lua, "GetFunction");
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
        lua_pushinteger(lua, -1);
        lua_setfield(lua, -2, "Result");
        for (const auto& event : TES4::events)
        {
            if (!event.mSupported)
                continue;
            lua_pushinteger(lua, event.mId);
            lua_setfield(lua, -2, event.mName.data());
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
