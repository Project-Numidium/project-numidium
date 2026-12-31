#include "recordservice.hpp"
#include <components/misc/strings/algorithm.hpp>
#include "recorddraft.hpp"
#include "inventory.hpp"
#include "worldbindings.hpp"

namespace LuaV2::RecordService
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getRecord(lua_State* lua);
        int getByEditorId(lua_State* lua);
        int get(lua_State* lua);
        int getAll(lua_State* lua);
        int createRecord(lua_State* lua);
        int updateRecord(lua_State* lua);
    }

    void registerService(lua_State* lua, WorldBindings& view)
    {
        lua_pushlightuserdata(lua, &view);
        setFunction<getRecord>(lua, "GetRecord", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<getByEditorId>(lua, "GetByEditorId", 1);
        lua_pushlightuserdata(lua, &view);
        lua_pushnil(lua);
        setFunction<getAll>(lua, "GetAll", 2);
        if (!view.world().authority())
            return;
        lua_pushlightuserdata(lua, &view);
        setFunction<createRecord>(lua, "CreateRecord", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<updateRecord>(lua, "UpdateRecord", 1);
    }

    void pushCollections(lua_State* lua, WorldBindings& view, std::span<const RecordType* const> types)
    {
        lua_newtable(lua);
        for (const auto* type : types)
        {
            lua_newtable(lua);
            lua_pushlightuserdata(lua, &view);
            pushString(lua, type->mCollection);
            setFunction<get>(lua, "Get", 2);
            lua_pushlightuserdata(lua, &view);
            pushString(lua, type->mCollection);
            setFunction<getAll>(lua, "GetAll", 2);
            registerDraft(lua, view, *type);
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, type->mCollection.data());
        }
        lua_setreadonly(lua, -1, true);
    }

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        int getByEditorId(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto& records = view.world().mRecords;
            if (!records)
                return 0;
            const auto name = checkString(lua, 3);
            for (const auto& [key, record] : records->collection(checkString(lua, 2)))
            {
                const auto it = record.mFields.find("EditorId");
                if (it != record.mFields.end() && Misc::StringUtils::ciEqual(std::get<std::string>(it->second), name))
                {
                    view.push(lua, view.world().record(record));
                    return 1;
                }
            }
            return 0;
        }

        int getRecord(lua_State* lua)
        {
            auto& view = bindings(lua);
            view.push(lua, view.world().record("record:" + std::string(checkString(lua, 2))));
            return 1;
        }

        int get(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto group = checkString(lua, lua_upvalueindex(2));
            view.push(lua, view.world().record("record:" + std::string(checkString(lua, 2)), group));
            return 1;
        }

        int getAll(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto group = checkString(lua, lua_isnil(lua, lua_upvalueindex(2)) ? 2 : lua_upvalueindex(2));
            const auto& world = view.world();
            lua_newtable(lua);
            int index = 0;
            if (world.mRecords)
            {
                for (const auto& [key, definition] : world.mRecords->collection(group))
                {
                    view.push(lua, world.record(definition));
                    lua_rawseti(lua, -2, ++index);
                }
            }
            for (const auto& [id, node] : world.mDynamicRecords)
            {
                if (!node->mDefinition || node->mDefinition->mType->mCollection != group)
                    continue;
                view.push(lua, node);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        Attributes readOverrides(lua_State* lua, int index)
        {
            Attributes fields;
            luaL_checktype(lua, index, LUA_TTABLE);
            lua_pushnil(lua);
            while (lua_next(lua, index))
            {
                if (lua_type(lua, -2) != LUA_TSTRING)
                    throw std::invalid_argument("Expected a record field name");
                const std::string name(checkString(lua, -2));
                if (lua_type(lua, -1) == LUA_TNUMBER)
                    fields[name] = checkNumber(lua, -1);
                else if (lua_type(lua, -1) == LUA_TSTRING)
                    fields[name] = std::string(checkString(lua, -1));
                else
                    throw std::invalid_argument("Expected a string or number for " + name);
                lua_pop(lua, 1);
            }
            return fields;
        }

        int createRecord(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto source = checkObject(lua, 3, view);
            if (!source->mDefinition || source->mState.mRecordData || !view.world().mInventorySystem)
                throw std::invalid_argument("Expected a content record in a running world");
            auto& inventory = *view.world().mInventorySystem;
            view.push(lua, inventory.createRecord(checkString(lua, 2), *source->mDefinition, readOverrides(lua, 4)));
            return 1;
        }

        int updateRecord(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto record = checkObject(lua, 2, view);
            if (!view.world().mInventorySystem)
                throw std::invalid_argument("Expected a running world");
            view.world().mInventorySystem->updateRecord(record, readOverrides(lua, 3));
            return 0;
        }

        void pushValue(lua_State* lua, const Value& value)
        {
            if (const auto* text = std::get_if<std::string>(&value))
                pushString(lua, *text);
            else if (const auto* number = std::get_if<double>(&value))
                lua_pushnumber(lua, *number);
            else
                lua_pushboolean(lua, std::get<bool>(value));
        }
    }

    bool pushField(lua_State* lua, const RecordDefinition& record, std::string_view field)
    {
        if (const auto entry = record.mFields.find(field); entry != record.mFields.end())
            pushValue(lua, entry->second);
        else if (const auto array = record.mArrays.find(field); array != record.mArrays.end())
        {
            int index = 0;
            lua_createtable(lua, static_cast<int>(array->second.size()), 0);
            for (const auto& value : array->second)
            {
                pushValue(lua, value);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
        }
        else if (const auto rows = record.mRows.find(field); rows != record.mRows.end())
        {
            int index = 0;
            lua_createtable(lua, static_cast<int>(rows->second.size()), 0);
            for (const auto& row : rows->second)
            {
                lua_newtable(lua);
                for (const auto& [key, value] : row)
                {
                    pushValue(lua, value);
                    lua_setfield(lua, -2, key.c_str());
                }
                lua_setreadonly(lua, -1, true);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
        }
        else
            return false;
        return true;
    }
}
