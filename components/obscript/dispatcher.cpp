#include "context.hpp"

#include <components/debug/debuglog.hpp>

namespace OBScript
{
    using namespace LuaUtil::Binding;

    const char* eventName(int code)
    {
        switch (code)
        {
            case -1: return "Result";
            case 0: return "GameMode";
            case 1: return "MenuMode";
            case 2: return "OnActivate";
            case 8: return "OnHit";
            case 10: return "OnDeath";
            case 25: return "OnStartCombat";
            case 16: return "OnPackageDone";
            case 20: return "OnPackageChange";
            case 24: return "OnTrigger";
            default: return nullptr;
        }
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

    int command(lua_State* lua)
    {
        const int op = luaL_checkinteger(lua, 2);
        lua_rawgeti(lua, lua_upvalueindex(1), op);
        if (!lua_isfunction(lua, -1))
        {
            const char* label = "<unknown>";
            switch (op)
            {
                case 0x1003: label = "SetEssential"; break;
                case 0x1060: label = "EnablePlayerControls"; break;
                case 0x1061: label = "DisablePlayerControls"; break;
                case 0x1064: label = "PickIdle"; break;
                case 0x115e: label = "Autosave"; break;
            }
            report(lua, std::format("unimplemented command {} (opcode 0x{:04X}, function {})", label, op, op - 0x1000));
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
