#include "recorddraft.hpp"

#include "inventory.hpp"
#include "morrowindrecords.hpp"
#include "worldbindings.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int createDraft(lua_State* lua);
        int create(lua_State* lua);
        int addEffect(lua_State* lua);

        bool hasEffects(std::string_view group)
        {
            return group == "Spells" || group == "Potions" || group == "Enchantments";
        }
    }

    void registerDraft(lua_State* lua, WorldBindings& view, const RecordType& type)
    {
        const bool spawnable = type.isA("ActorRecord") || type.isA("ContainerRecord");
        if (!view.world().authority() || (!type.isA("ItemRecord") && !spawnable && !hasEffects(type.mCollection)))
            return;
        lua_pushlightuserdata(lua, &view);
        pushString(lua, type.mCollection);
        setFunction<createDraft>(lua, "CreateDraft", 2);
        lua_pushlightuserdata(lua, &view);
        pushString(lua, type.mCollection);
        setFunction<create>(lua, "Create", 2);
    }

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        Value scalar(lua_State* lua)
        {
            if (lua_type(lua, -1) == LUA_TNUMBER)
                return checkNumber(lua, -1);
            if (lua_type(lua, -1) == LUA_TSTRING)
                return std::string(checkString(lua, -1));
            throw std::invalid_argument("Expected a string or number in a record draft");
        }

        Attributes readEffect(lua_State* lua, int index)
        {
            luaL_checktype(lua, index, LUA_TTABLE);
            Attributes row;
            lua_pushnil(lua);
            while (lua_next(lua, index))
            {
                if (lua_type(lua, -2) != LUA_TSTRING || row.size() == 8)
                    throw std::invalid_argument("Invalid effect field");
                row.emplace(checkString(lua, -2), scalar(lua));
                lua_pop(lua, 1);
            }
            return row;
        }

        void pushFields(lua_State* lua, const Attributes& fields)
        {
            for (const auto& [key, value] : fields)
            {
                if (const auto* number = std::get_if<double>(&value))
                    lua_pushnumber(lua, *number);
                else
                    pushString(lua, std::get<std::string>(value));
                lua_setfield(lua, -2, key.c_str());
            }
        }

        const RecordDefinition& definition(lua_State* lua, WorldBindings& view, int index, std::string_view group)
        {
            const auto object = checkObject(lua, index, view);
            if (!object->mDefinition || object->mDefinition->mType->mCollection != group)
                throw std::invalid_argument("Expected record from " + std::string(group));
            return *object->mDefinition;
        }

        int addEffect(lua_State* lua)
        {
            luaL_checktype(lua, 1, LUA_TTABLE);
            const auto& effect = definition(lua, bindings(lua), 2, "MagicEffects");
            auto row = lua_isnoneornil(lua, 3) ? Attributes{} : readEffect(lua, 3);
            row["EffectId"] = effect.mId;
            const int count = lua_objlen(lua, 1);
            if (count >= 8)
                throw std::invalid_argument("Too many effects");
            lua_newtable(lua);
            pushFields(lua, row);
            lua_rawseti(lua, 1, count + 1);
            return 0;
        }

        int createDraft(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto group = checkString(lua, lua_upvalueindex(2));
            const bool copy = !lua_isnoneornil(lua, 2);
            const auto* source = copy ? &definition(lua, view, 2, group) : nullptr;
            if (!source && !hasEffects(group))
                throw std::invalid_argument("This collection requires a source record");

            lua_newtable(lua);
            if (source)
            {
                lua_pushvalue(lua, 2);
                lua_setfield(lua, -2, "Source");
                if (group != "Enchantments")
                {
                    pushString(lua, source->mName);
                    lua_setfield(lua, -2, "Name");
                }
                if (source->mType->isA("ContainerRecord"))
                {
                    if (source->mFields.contains("Capacity"))
                        pushFields(lua, { { "Capacity", source->mFields.at("Capacity") } });
                }
                else if (source->mType->isA("ItemRecord"))
                {
                    pushString(lua, source->mModel);
                    lua_setfield(lua, -2, "Model");
                    for (const auto* field : { "Weight", "Value", "Icon" })
                        if (const auto found = source->mFields.find(field); found != source->mFields.end())
                            pushFields(lua, { { field, found->second } });
                    if (source->mFields.contains("EnchantmentId"))
                    {
                        const auto& id = std::get<std::string>(source->mFields.at("EnchantmentId"));
                        view.push(lua, view.world().record("record:" + id, "Enchantments"));
                        lua_setfield(lua, -2, "Enchantment");
                    }
                }
                else
                    for (const auto* field : { "Type", "Flags", "Cost", "Charge" })
                        if (const auto found = source->mFields.find(field); found != source->mFields.end())
                            pushFields(lua, { { field, found->second } });
            }
            if (hasEffects(group))
            {
                lua_newtable(lua);
                if (source && source->mRows.contains("Effects"))
                {
                    int index = 0;
                    for (const auto& row : source->mRows.at("Effects"))
                    {
                        lua_newtable(lua);
                        pushFields(lua, row);
                        lua_rawseti(lua, -2, ++index);
                    }
                }
                lua_newtable(lua);
                lua_newtable(lua);
                lua_pushlightuserdata(lua, &view);
                setFunction<addEffect>(lua, "Add", 1);
                lua_setreadonly(lua, -1, true);
                lua_setfield(lua, -2, "__index");
                lua_pushboolean(lua, false);
                lua_setfield(lua, -2, "__metatable");
                lua_setreadonly(lua, -1, true);
                lua_setmetatable(lua, -2);
                lua_setfield(lua, -2, "Effects");
            }
            return 1;
        }

        int create(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto* inventory = view.world().mInventorySystem;
            if (!inventory)
                throw std::invalid_argument("Expected an active SERVER world");
            auto draft = readDraft(lua, view, 2, checkString(lua, lua_upvalueindex(2)));
            view.push(lua, inventory->publishRecord(inventory->prepareRecord(std::move(draft))));
            return 1;
        }
    }

    RecordDraft readDraft(lua_State* lua, WorldBindings& view, int index, std::string_view group)
    {
        luaL_checktype(lua, index, LUA_TTABLE);
        RecordDraft draft{ std::string(group) };
        lua_pushnil(lua);
        while (lua_next(lua, index))
        {
            if (lua_type(lua, -2) != LUA_TSTRING || draft.mFields.size() > 16)
                throw std::invalid_argument("Invalid draft field");
            const auto key = checkString(lua, -2);
            if (key == "Source")
            {
                const auto& source = definition(lua, view, -1, group);
                const auto node = checkObject(lua, -1, view);
                if (!node->mState.mRecordData)
                    draft.mSource = source.mId;
                else if (!node->mState.mRecord.empty())
                    draft.mSource = node->mState.mRecord.substr(7);
            }
            else if (key == "RecordId")
                draft.mId = std::string(checkString(lua, -1));
            else if (key == "EnchantmentId")
                throw std::invalid_argument("Use an Enchantment record");
            else if (key == "Enchantment")
                draft.mFields["EnchantmentId"] = definition(lua, view, -1, "Enchantments").mId;
            else if (key == "Effects")
            {
                const auto list = lua_gettop(lua);
                luaL_checktype(lua, list, LUA_TTABLE);
                const int count = lua_objlen(lua, list);
                if (count < 1 || count > 8)
                    throw std::invalid_argument("Expected one to eight effects");
                for (int i = 1; i <= count; ++i)
                {
                    lua_rawgeti(lua, list, i);
                    draft.mEffects.push_back(readEffect(lua, lua_gettop(lua)));
                    lua_pop(lua, 1);
                }
            }
            else
                draft.mFields.emplace(key, scalar(lua));
            lua_pop(lua, 1);
        }
        return draft;
    }
}
