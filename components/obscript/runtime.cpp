#include "tes4registry.hpp"
#include "context.hpp"
#include "runtime.hpp"

#include <components/misc/strings/algorithm.hpp>

namespace OBScript
{
    using namespace LuaUtil::Binding;

    namespace
    {
        void loadBlocks(lua_State* lua, int record, int program, int operands, int output)
        {
            StackGuard guard(lua);
            lua_newtable(lua);
            const int refs = lua_gettop(lua);
            const int count = lua_tointeger(lua, field(lua, program, "Count"));
            const int offset = lua_tointeger(lua, field(lua, program, "Offset"));
            for (int i = 1; i <= count; ++i)
            {
                lua_rawgeti(lua, operands, offset + i);
                lua_rawseti(lua, refs, i);
            }
            pushDecoder(lua);
            lua_getfield(lua, -1, "Decode");
            lua_getfield(lua, program, "Bytecode");
            lua_pushvalue(lua, refs);
            if (lua_pcall(lua, 2, 1, 0) != 0)
            {
                report(lua, "decode failed " + std::string(checkString(lua, -1)), record);
                return;
            }
            const int blocks = lua_gettop(lua);
            for (int i = 1; i <= lua_objlen(lua, blocks); ++i)
            {
                StackGuard blockGuard(lua);
                lua_rawgeti(lua, blocks, i);
                const int block = lua_gettop(lua);
                const int event = lua_tointeger(lua, field(lua, block, "Event"));
                const auto* name = eventName(event);
                if (!name || (event != -1 && !TES4::events[event].mSupported))
                {
                    report(lua, std::format("{} event {} ({})", name ? "unsupported" : "unknown",
                        name ? name : "<unknown>", event), record);
                    continue;
                }
                lua_pushvalue(lua, refs);
                lua_setfield(lua, block, "Refs");
                lua_pushvalue(lua, record);
                lua_setfield(lua, block, "Source");
                for (const char* key : { "Stage", "Entry" })
                {
                    lua_getfield(lua, program, key);
                    lua_setfield(lua, block, key);
                }
                lua_pushvalue(lua, block);
                lua_rawseti(lua, output, lua_objlen(lua, output) + 1);
            }
        }
    }

    // Share immutable decoded blocks across owners. Locals and failure state
    // belong to each attachment, never to the underlying script record.
    void loadPrograms(lua_State* lua, int record)
    {
        const auto id = textField(lua, record, "RecordId");
        const int cache = field(lua, 1, "Programs");
        if (lua_getfield(lua, cache, id.c_str()) == LUA_TTABLE)
            return;
        lua_pop(lua, 1);
        lua_newtable(lua);
        const int output = lua_gettop(lua);
        lua_pushvalue(lua, output);
        lua_setfield(lua, cache, id.c_str());
        StackGuard guard(lua);
        const int programs = field(lua, record, "Programs");
        const int operands = field(lua, record, "Operands");
        if (!lua_istable(lua, programs))
            return;
        for (int i = 1; i <= lua_objlen(lua, programs); ++i)
        {
            lua_rawgeti(lua, programs, i);
            loadBlocks(lua, record, lua_gettop(lua), operands, output);
            lua_pop(lua, 1);
        }
    }

    int attach(lua_State* lua)
    {
        luaL_checkstack(lua, 32, "OBScript attachment");
        if (lua_isnoneornil(lua, 3))
            return 0;
        lua_pushvalue(lua, 3);
        lua_setfield(lua, 2, "Record");
        const auto script = textField(lua, 3, "ScriptId");
        if (!script.empty() && lua_getfield(lua, 2, "Code") == LUA_TNIL)
        {
            const int records = field(lua, 1, "Records");
            method(lua, records, "GetRecord");
            pushString(lua, script);
            call(lua, 2, 1);
            const int source = lua_gettop(lua);
            if (!lua_isnil(lua, source))
            {
                loadPrograms(lua, source);
                lua_setfield(lua, 2, "Code");
                lua_newtable(lua);
                const int slots = lua_gettop(lua);
                const int vars = field(lua, source, "Variables");
                if (lua_istable(lua, vars))
                {
                    for (int i = 1; i <= lua_objlen(lua, vars); ++i)
                    {
                        lua_rawgeti(lua, vars, i);
                        const auto name = Misc::StringUtils::lowerCase(textField(lua, -1, "Name"));
                        lua_getfield(lua, -1, "Index");
                        lua_setfield(lua, slots, name.c_str());
                        lua_pop(lua, 1);
                    }
                }
                lua_pushvalue(lua, slots);
                lua_setfield(lua, 2, "Slots");
                const int instances = field(lua, 1, "Instances");
                lua_pushvalue(lua, 2);
                lua_rawseti(lua, instances, lua_objlen(lua, instances) + 1);
            }
            else
                report(lua, "missing script " + script, 3);
        }
        lua_pushvalue(lua, 2);
        return 1;
    }
}
