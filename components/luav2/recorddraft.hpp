#pragma once

#include <string_view>

struct lua_State;

namespace LuaV2
{
    struct RecordDraft;
    struct RecordType;
    class WorldBindings;

    void registerDraft(lua_State* lua, WorldBindings& bindings, const RecordType& type);
    RecordDraft readDraft(lua_State* lua, WorldBindings& bindings, int index, std::string_view group);
}
