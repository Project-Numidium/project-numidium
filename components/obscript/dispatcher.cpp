#include "tes4registry.hpp"
#include "context.hpp"

#include <components/debug/debuglog.hpp>

namespace OBScript
{
    using namespace LuaUtil::Binding;

    const char* eventName(int code)
    {
        if (code == -1)
            return "Result";
        return static_cast<unsigned>(code) < std::size(TES4::events) ? TES4::events[code].mName.data() : nullptr;
    }

    int warn(lua_State* lua)
    {
        lua_settop(lua, 4);
        const auto message = checkString(lua, 2);
        int source = 3;
        int owner = 4;
        std::string context;
        if (lua_isnil(lua, source) && lua_getfield(lua, 1, "Block") == LUA_TTABLE)
        {
            const int block = lua_gettop(lua);
            source = field(lua, block, "Source");
            owner = field(lua, 1, "Owner");
            const int event = lua_tointeger(lua, field(lua, block, "Event"));
            context = std::format(" event={}", eventName(event));
            const int stage = lua_tointeger(lua, field(lua, block, "Stage"));
            if (stage >= 0)
                context += std::format(" stage={} entry={}", stage, textField(lua, block, "Entry"));
        }
        const auto id = lua_isnil(lua, source) ? "<unknown>" : textField(lua, source, "RecordId");
        const auto key = std::format("{}{} {}", id, context, message);
        const int seen = field(lua, 1, "Warnings");
        pushString(lua, key);
        lua_rawget(lua, seen);
        if (!lua_isnil(lua, -1))
            return 0;
        pushString(lua, key);
        lua_pushboolean(lua, true);
        lua_rawset(lua, seen);
        if (!lua_isnil(lua, owner))
            context += " owner=" + textField(lua, owner, "Id");
        const auto name = lua_isnil(lua, source) ? "" : textField(lua, source, "EditorId");
        Log(Debug::Warning) << "SERVER OBScript " << (name.empty() ? id : name + " (" + id + ")")
                            << context << ": " << message;
        return 0;
    }

    void report(lua_State* lua, std::string_view message, int source)
    {
        StackGuard guard(lua);
        method(lua, 1, "Warn");
        pushString(lua, message);
        if (source)
            lua_pushvalue(lua, source);
        call(lua, source ? 3 : 2, 0);
    }

    namespace
    {
        // A registered handler must never receive an instance's executable
        // blocks, the private world context or mutable cached SCRO entries.
        void pushReference(lua_State* lua, int ref)
        {
            lua_newtable(lua);
            for (const char* key : { "Id", "Form" })
            {
                lua_getfield(lua, ref, key);
                lua_setfield(lua, -2, key);
            }
            lua_setreadonly(lua, -1, true);
        }
    }

    void reportMissingCommand(lua_State* lua, unsigned op, int count)
    {
        const auto* fn = TES4::find(op - TES4::opcodeBase);
        report(lua, std::format("{} command {}({}) (opcode 0x{:04X}, function {}, argc={})",
            fn ? "unimplemented" : "unknown", TES4::label(op), fn ? fn->mParameters : "", op,
            op - TES4::opcodeBase, count));
    }

    int command(lua_State* lua)
    {
        const int op = luaL_checkinteger(lua, 2);
        lua_rawgeti(lua, lua_upvalueindex(1), op);
        if (!lua_isfunction(lua, -1))
        {
            reportMissingCommand(lua, op, lua_objlen(lua, 4));
            return 0;
        }
        pushReference(lua, 3);
        for (int i = 1; i <= lua_objlen(lua, 4); ++i)
        {
            lua_rawgeti(lua, 4, i);
            if (lua_istable(lua, -1))
            {
                pushReference(lua, lua_gettop(lua));
                lua_rawseti(lua, 4, i);
            }
            lua_pop(lua, 1);
        }
        lua_pushvalue(lua, 4);
        call(lua, 2, 1);
        return 1;
    }
}
