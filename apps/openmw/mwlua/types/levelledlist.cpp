#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadlevlist.hpp>
#include <components/lua/readonly.hpp>
#include <components/lua/util.hpp>

#include "../../mwbase/environment.hpp"
#include "../../mwbase/world.hpp"
#include "../../mwmechanics/levelledlist.hpp"

#include <format>
#include <variant>

namespace
{
    struct MutableLevelItemList
    {
        std::variant<MWLua::MutableRecord<ESM::CreatureLevList>, MWLua::MutableRecord<ESM::ItemLevList>> mRecord;

        std::vector<ESM::LevelledListBase::LevelItem>& find()
        {
            return std::visit([](auto& rec) -> auto& { return rec.find().mList; }, mRecord);
        }

        const std::vector<ESM::LevelledListBase::LevelItem>& find() const
        {
            return std::visit([](const auto& rec) -> const auto& { return rec.find().mList; }, mRecord);
        }
    };

    struct MutableLevelItem
    {
        MutableLevelItemList mList;
        uint32_t mIndex;

        ESM::LevelledListBase::LevelItem& find() { return mList.find().at(mIndex); }

        const ESM::LevelledListBase::LevelItem& find() const { return mList.find().at(mIndex); }
    };
}

namespace MWLua
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using LevelItem = ESM::LevelledListBase::LevelItem;
        constexpr char itemType[] = "ESM3_LevelledListItem";
        constexpr char mutableItemType[] = "ESM3_MutableLevelledListItem";
        constexpr char listType[] = "ESM3_MutableLevelItemList";

        LevelItem readItem(lua_State* lua, int index)
        {
            if (const auto* item = static_cast<const MutableLevelItem*>(testUserdata(lua, index, mutableItemType)))
                return item->find();
            if (const auto* item = static_cast<const LevelItem*>(testUserdata(lua, index, itemType)))
                return *item;
            const Types::DraftTable draft(lua, index);
            LevelItem item{};
            draft.assign("level", item.mLevel);
            draft.assign("id", item.mId);
            return item;
        }

        std::vector<LevelItem> readItems(lua_State* lua, int index)
        {
            if (const auto* view = static_cast<const MutableLevelItemList*>(testUserdata(lua, index, listType)))
                return view->find();
            if (!lua_istable(lua, index))
                throw std::runtime_error("Expected a table of levelled entries");
            const int count = static_cast<int>(lua_objlen(lua, index));
            std::vector<LevelItem> result;
            result.reserve(count);
            for (int i = 1; i <= count; ++i)
            {
                lua_pushinteger(lua, i);
                lua_gettable(lua, index);
                result.push_back(readItem(lua, -1));
                lua_pop(lua, 1);
            }
            return result;
        }

        void pushItemField(lua_State* lua, const LevelItem& item)
        {
            const auto key = checkString(lua, 2);
            if (key == "id")
                LuaUtil::pushRefId(lua, item.mId);
            else if (key == "level")
                lua_pushinteger(lua, item.mLevel);
            else
                lua_pushnil(lua);
        }

        void registerItems(lua_State* lua)
        {
            if (luaL_newmetatable(lua, itemType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& item = *static_cast<const LevelItem*>(luaL_checkudata(state, 1, itemType));
                    pushString(
                        state, std::format("ESM3_LevelledListItem[{}, {}]", item.mId.toDebugString(), item.mLevel));
                    return 1;
                }>(lua, "__tostring");
                setFunction<+[](lua_State* state) -> int {
                    pushItemField(state, *static_cast<const LevelItem*>(luaL_checkudata(state, 1, itemType)));
                    return 1;
                }>(lua, "__index");
            }
            lua_pop(lua, 1);
            if (luaL_newmetatable(lua, mutableItemType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& view
                        = *static_cast<const MutableLevelItem*>(luaL_checkudata(state, 1, mutableItemType));
                    pushItemField(state, view.find());
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    auto& item = static_cast<MutableLevelItem*>(luaL_checkudata(state, 1, mutableItemType))->find();
                    const auto key = checkString(state, 2);
                    if (key == "id")
                        item.mId = Types::readField<ESM::RefId>(state, 3);
                    else if (key == "level")
                        item.mLevel = checkInteger<uint16_t>(state, 3);
                    else
                        throw std::runtime_error("Levelled entry property is read-only");
                    return 0;
                }>(lua, "__newindex");
            }
            lua_pop(lua, 1);
            if (luaL_newmetatable(lua, listType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& view = *static_cast<const MutableLevelItemList*>(luaL_checkudata(state, 1, listType));
                    lua_pushnumber(state, static_cast<lua_Number>(view.find().size()));
                    return 1;
                }>(lua, "__len");
                setFunction<+[](lua_State* state) -> int {
                    const auto& view = *static_cast<const MutableLevelItemList*>(luaL_checkudata(state, 1, listType));
                    if (const auto index = collectionIndex(state, 2, view.find().size()))
                        pushUserdata(state, mutableItemType, MutableLevelItem{ view, static_cast<uint32_t>(*index) });
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    auto& values = static_cast<MutableLevelItemList*>(luaL_checkudata(state, 1, listType))->find();
                    const auto index = collectionIndex(state, 2, values.size() + 1);
                    if (!index)
                        throw std::runtime_error("index out of range");
                    if (lua_isnil(state, 3))
                    {
                        if (*index < values.size())
                            values.erase(values.begin() + *index);
                    }
                    else
                    {
                        auto value = readItem(state, 3);
                        if (*index == values.size())
                            values.emplace_back(std::move(value));
                        else
                            values[*index] = std::move(value);
                    }
                    return 0;
                }>(lua, "__newindex");
                setArrayIteration(lua);
            }
            lua_pop(lua, 1);
        }

        unsigned char chanceNone(float chance)
        {
            return static_cast<unsigned char>(std::clamp(chance, 0.f, 1.f) * 100.f);
        }

        template <class T, bool Writable>
        void registerLevelledList(lua_State* lua)
        {
            constexpr bool creature = std::is_same_v<T, ESM::CreatureLevList>;
            registerItems(lua);
            Types::RecordFields<T, Writable> record(
                lua, creature ? "ESM3_CreatureLevelledList" : "ESM3_ItemLevelledList");
            record.idProperty(false);
            record.template flag<T::AllLevels, &T::mFlags>("calculateFromAllLevels");
            if constexpr (!creature)
                record.template flag<T::Each, &T::mFlags>("calculateForEach");
            record.template property<[](const T& list) { return std::clamp(list.mChanceNone / 100.f, 0.f, 1.f); },
                [](T& list, lua_State* state, int index) {
                    list.mChanceNone = chanceNone(Types::readField<float>(state, index));
                }>("chanceNone");
            const char* key = creature ? "creatures" : "items";
            if constexpr (Writable)
                record.template stackProperty<[](lua_State* state, const MutableRecord<T>& list) {
                    pushUserdata(state, listType, MutableLevelItemList{ list });
                },
                    [](lua_State* state, MutableRecord<T>& list, int index) {
                        if (lua_isnil(state, index))
                            list.find().mList.clear();
                        else
                            list.find().mList = readItems(state, index);
                    }>(key);
            else
            {
                record.template stackProperty<[](lua_State* state, const RecordValue<T>& list) {
                    const auto& items = list.mRecord->mList;
                    lua_createtable(state, static_cast<int>(items.size()), 0);
                    int i = 1;
                    for (const auto& item : items)
                    {
                        pushUserdata(state, itemType, item);
                        lua_rawseti(state, -2, i++);
                    }
                }>(key);
                record.template method<[](lua_State* state, const T& list) -> int {
                    auto& rng = MWBase::Environment::get().getWorld()->getPrng();
                    LuaUtil::pushRefId(
                        state, MWMechanics::getLevelledItem(&list, creature, rng, checkInteger(state, 2)));
                    return 1;
                }>("getRandomId");
            }
            record.finish();
        }

        template <class T>
        T readList(lua_State* lua, int index, const char* key)
        {
            const Types::DraftTable draft(lua, index);
            auto value = draft.fromTemplate<T>();
            if (const auto chance = draft.get<float>("chanceNone"))
                value.mChanceNone = chanceNone(*chance);
            draft.withField(key, [&](lua_State* state, int field) { value.mList = readItems(state, field); });
            draft.flag("calculateFromAllLevels", value.mFlags, T::AllLevels);
            if constexpr (std::is_same_v<T, ESM::ItemLevList>)
                draft.flag("calculateForEach", value.mFlags, T::Each);
            return value;
        }
    }

    ESM::CreatureLevList tableToCreatureLevList(lua_State* lua, int index)
    {
        return readList<ESM::CreatureLevList>(lua, index, "creatures");
    }

    void addLevelledCreatureBindings(lua_State* lua, const Context&)
    {
        registerLevelledList<ESM::CreatureLevList, false>(lua);
        Types::addDraftFunction<tableToCreatureLevList>(lua);
        addRecordFunctionBinding<ESM::CreatureLevList>(lua);
    }

    void addMutableCreatureLevListType(lua_State* lua)
    {
        registerLevelledList<ESM::CreatureLevList, true>(lua);
    }

    ESM::ItemLevList tableToItemLevList(lua_State* lua, int index)
    {
        return readList<ESM::ItemLevList>(lua, index, "items");
    }

    void pushLevelledItemBindings(lua_State* lua)
    {
        lua_newtable(lua);
        registerLevelledList<ESM::ItemLevList, false>(lua);
        Types::addDraftFunction<tableToItemLevList>(lua);
        addRecordFunctionBinding<ESM::ItemLevList>(lua);
        LuaUtil::wrapReadOnly(lua);
    }

    void addMutableItemLevListType(lua_State* lua)
    {
        registerLevelledList<ESM::ItemLevList, true>(lua);
    }
}