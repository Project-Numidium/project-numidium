#include "types.hpp"

#include "../magictypebindings.hpp"
#include "nativerecord.hpp"

#include <components/esm3/effectlist.hpp>
#include <components/esm3/loadingr.hpp>

#include "../../mwmechanics/spellutil.hpp"

namespace MWLua
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using Data = ESM::Ingredient::IRDTstruct;
        constexpr std::size_t numEffects = 4;
        constexpr char listType[] = "ESM3_MutableIngredientEffectsList";
        constexpr char itemType[] = "ESM3_MutableIngredientEffectsListItem";

        struct Effects
        {
            MutableRecord<ESM::Ingredient> mIngredient;
        };

        struct Effect
        {
            MutableRecord<ESM::Ingredient> mIngredient;
            std::size_t mIndex;
        };

        constexpr std::pair<const char*, ESM::RefId (Data::*)[numEffects]> fields[] = { { "id", &Data::mEffectID },
            { "affectedAttribute", &Data::mAttributes }, { "affectedSkill", &Data::mSkills } };

        void setEffect(lua_State* lua, int value, Data& data, std::size_t index)
        {
            for (const auto& [key, member] : fields)
                (data.*member)[index] = {};
            if (!lua_isnil(lua, value))
            {
                const Types::DraftTable table(lua, value);
                for (const auto& [key, member] : fields)
                    table.assign(key, (data.*member)[index]);
            }
        }

        void setEffects(lua_State* lua, int value, Data& data)
        {
            if (const auto* list = static_cast<const Effects*>(testUserdata(lua, value, listType)))
            {
                const auto& source = list->mIngredient.find().mData;
                for (const auto& [key, member] : fields)
                    std::copy_n(source.*member, numEffects, data.*member);
                return;
            }
            if (!lua_istable(lua, value) && !lua_isnil(lua, value))
                throw std::runtime_error("Expected a table of ingredient effects");
            const auto count = static_cast<std::size_t>(lua_objlen(lua, value));
            for (std::size_t i = 0; i < numEffects; ++i)
            {
                if (i < count)
                {
                    lua_pushnumber(lua, static_cast<lua_Number>(i + 1));
                    lua_gettable(lua, value);
                }
                else
                    lua_pushnil(lua);
                setEffect(lua, -1, data, i);
                lua_pop(lua, 1);
            }
        }

        void registerEffects(lua_State* lua)
        {
            if (luaL_newmetatable(lua, listType))
            {
                setFunction<+[](lua_State* state) -> int {
                    lua_pushinteger(state, numEffects);
                    return 1;
                }>(lua, "__len");
                setFunction<+[](lua_State* state) -> int {
                    const auto& list = *static_cast<const Effects*>(luaL_checkudata(state, 1, listType));
                    list.mIngredient.find();
                    if (const auto index = collectionIndex(state, 2, numEffects))
                        pushUserdata(state, itemType, Effect{ list.mIngredient, *index });
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    auto& list = *static_cast<Effects*>(luaL_checkudata(state, 1, listType));
                    const auto index = collectionIndex(state, 2, numEffects);
                    if (!index)
                        throw std::runtime_error("index out of range");
                    setEffect(state, 3, list.mIngredient.find().mData, *index);
                    return 0;
                }>(lua, "__newindex");
                setArrayIteration(lua);
            }
            lua_pop(lua, 1);

            if (luaL_newmetatable(lua, itemType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& item = *static_cast<const Effect*>(luaL_checkudata(state, 1, itemType));
                    const auto key = checkString(state, 2);
                    for (const auto& [name, member] : fields)
                    {
                        if (key == name)
                        {
                            LuaUtil::pushRefId(state, (item.mIngredient.find().mData.*member)[item.mIndex]);
                            return 1;
                        }
                    }
                    lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    auto& item = *static_cast<Effect*>(luaL_checkudata(state, 1, itemType));
                    const auto key = checkString(state, 2);
                    for (const auto& [name, member] : fields)
                    {
                        if (key == name)
                        {
                            (item.mIngredient.find().mData.*member)[item.mIndex]
                                = Types::readField<ESM::RefId>(state, 3);
                            return 0;
                        }
                    }
                    throw std::runtime_error("Ingredient effect property is read-only");
                }>(lua, "__newindex");
            }
            lua_pop(lua, 1);
        }

        template <bool Writable>
        void registerIngredient(lua_State* lua)
        {
            Types::RecordFields<ESM::Ingredient, Writable> record(lua, "ESM3_Ingredient");
            record.idProperty(false);
            record.template field<&ESM::Ingredient::mName>("name");
            record.model();
            record.template field<&ESM::Ingredient::mScript>("mwscript");
            record.icon();
            record.template field<&ESM::Ingredient::mData, &Data::mWeight>("weight");
            record.template field<&ESM::Ingredient::mData, &Data::mValue>("value");
            if constexpr (Writable)
            {
                registerEffects(lua);
                record.template stackProperty<[](lua_State* state, const MutableRecord<ESM::Ingredient>& value) {
                    pushUserdata(state, listType, Effects{ value });
                },
                    [](lua_State* state, MutableRecord<ESM::Ingredient>& value, int index) {
                        setEffects(state, index, value.find().mData);
                    }>("effects");
            }
            else
                record.template stackProperty<[](lua_State* state, const RecordValue<ESM::Ingredient>& value) {
                    lua_createtable(state, numEffects, 0);
                    for (uint32_t i = 0; i < numEffects; ++i)
                    {
                        if (const auto effect = MWMechanics::getIngredientEffect(value.mRecord, i))
                        {
                            pushEffectParams(state, *effect);
                            lua_rawseti(state, -2, i + 1);
                        }
                    }
                }>("effects");
            record.finish();
        }
    }

    ESM::Ingredient tableToIngredient(lua_State* lua, int index)
    {
        const Types::DraftTable draft(lua, index);
        auto value = draft.fromTemplate<ESM::Ingredient>();
        draft.assign("name", value.mName);
        draft.model(value.mModel);
        draft.assign("mwscript", value.mScript);
        draft.assign("icon", value.mIcon);
        draft.assign("weight", value.mData.mWeight);
        draft.assign("value", value.mData.mValue);
        draft.withField("effects", [&](lua_State* state, int field) { setEffects(state, field, value.mData); });
        return value;
    }

    void addMutableIngredientType(lua_State* lua)
    {
        registerIngredient<true>(lua);
    }

    void addIngredientBindings(lua_State* lua, const Context&)
    {
        registerIngredient<false>(lua);
        addRecordFunctionBinding<ESM::Ingredient>(lua);
        Types::addDraftFunction<tableToIngredient>(lua);
    }
}
