#ifndef NUMIDIUM_COMPONENTS_LUAV2_RECORDSERVICE_H
#define NUMIDIUM_COMPONENTS_LUAV2_RECORDSERVICE_H

#include "recordcatalog.hpp"

#include <span>

struct lua_State;

namespace LuaV2
{
    class WorldBindings;

    namespace RecordService
    {
        void registerService(lua_State* lua, WorldBindings& view);
        void pushCollections(lua_State* lua, WorldBindings& view, std::span<const RecordType* const> types);
        bool pushField(lua_State* lua, const RecordDefinition& record, std::string_view field);
    }
}

#endif
