#include "racebindings.hpp"

#include <components/esm/attr.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/lua/luastate.hpp>

#include "../mwbase/environment.hpp"
#include "../mwworld/esmstore.hpp"

#include "idcollectionbindings.hpp"
#include "recordstore.hpp"
#include "types/nativerecord.hpp"

#include <format>

namespace
{
    using namespace LuaUtil::Binding;
    using MWLua::Types::DraftTable;
    using MWLua::Types::readField;

    struct RaceAttributes
    {
        const ESM::Race* mRace;
    };

    struct MutableRaceAttributes
    {
        MWLua::MutableRecord<ESM::Race> mRace;

        std::map<ESM::RefId, ESM::Race::AttributeValues>& find() { return mRace.find().mData.mAttributeValues; }

        const std::map<ESM::RefId, ESM::Race::AttributeValues>& find() const
        {
            return mRace.find().mData.mAttributeValues;
        }
    };

    struct IndexedMutableRaceAttributes
    {
        MWLua::MutableRecord<ESM::Race> mRace;
        ESM::RefId mAttribute;
    };

    struct RaceSpells
    {
        MWLua::MutableRecord<ESM::Race> mRace;

        std::vector<ESM::RefId>& find() { return mRace.find().mPowers.mList; }

        const std::vector<ESM::RefId>& find() const { return mRace.find().mPowers.mList; }
    };

    struct RaceSkills
    {
        MWLua::MutableRecord<ESM::Race> mRace;

        std::array<ESM::Race::SkillBonus, 7>& find() { return mRace.find().mData.mBonus; }

        const std::array<ESM::Race::SkillBonus, 7>& find() const { return mRace.find().mData.mBonus; }
    };

    enum class HeightWeight
    {
        Height,
        Weight
    };

    struct RaceHeightWeight
    {
        MWLua::MutableRecord<ESM::Race> mRace;
        HeightWeight mType;

        static float get(const ESM::Race& race, HeightWeight type, bool male)
        {
            if (type == HeightWeight::Height)
            {
                if (male)
                    return race.mData.mMaleHeight;
                return race.mData.mFemaleHeight;
            }
            if (male)
                return race.mData.mMaleWeight;
            return race.mData.mFemaleWeight;
        }

        static void set(ESM::Race& race, HeightWeight type, bool male, float value)
        {
            if (value < 0.1f || value > 2.f)
                throw std::runtime_error("value must be in the range 0.1-2.0");
            if (type == HeightWeight::Height)
            {
                if (male)
                    race.mData.mMaleHeight = value;
                else
                    race.mData.mFemaleHeight = value;
            }
            else
            {
                if (male)
                    race.mData.mMaleWeight = value;
                else
                    race.mData.mFemaleWeight = value;
            }
        }

        float get(bool male) const { return get(mRace.find(), mType, male); }

        void set(bool male, float value) { set(mRace.find(), mType, male, value); }
    };
}

namespace MWLua
{
    namespace
    {
        using Types::beginView;
        using Types::checkView;
        using Types::finishArrayView;
        using Types::pushView;
        using Types::testView;

        void pushSexValues(lua_State* lua, lua_Number male, lua_Number female)
        {
            lua_createtable(lua, 0, 2);
            lua_pushnumber(lua, male);
            lua_setfield(lua, -2, "male");
            lua_pushnumber(lua, female);
            lua_setfield(lua, -2, "female");
            LuaUtil::wrapReadOnly(lua);
        }

        void setHeightWeight(ESM::Race& race, HeightWeight type, lua_State* lua, int index)
        {
            if (const auto* other = testView<RaceHeightWeight>(lua, index))
            {
                RaceHeightWeight::set(race, type, true, other->get(true));
                RaceHeightWeight::set(race, type, false, other->get(false));
            }
            else
            {
                const DraftTable table(lua, index);
                float male = 1.f;
                float female = 1.f;
                table.assign("male", male);
                table.assign("female", female);
                RaceHeightWeight::set(race, type, true, male);
                RaceHeightWeight::set(race, type, false, female);
            }
        }

        void setSpells(ESM::Race& race, lua_State* lua, int index)
        {
            auto& spells = race.mPowers.mList;
            if (const auto* other = testView<RaceSpells>(lua, index))
                spells = other->find();
            else
            {
                spells.clear();
                if (lua_isnil(lua, index))
                    return;
                const DraftTable table(lua, index);
                const size_t length = lua_objlen(lua, index);
                spells.reserve(length);
                for (size_t i = 0; i < length; ++i)
                {
                    lua_pushinteger(lua, static_cast<int>(LuaUtil::toLuaIndex(i)));
                    lua_gettable(lua, index);
                    const auto spell = readField<ESM::RefId>(lua, -1);
                    lua_pop(lua, 1);
                    if (!spell.empty())
                        spells.push_back(spell);
                }
            }
        }

        void setSkills(ESM::Race& race, lua_State* lua, int index)
        {
            auto& bonuses = race.mData.mBonus;
            if (const auto* other = testView<RaceSkills>(lua, index))
                bonuses = other->find();
            else
            {
                bonuses.fill({});
                if (lua_isnil(lua, index))
                    return;
                const DraftTable table(lua, index);
                size_t slot = 0;
                lua_pushnil(lua);
                while (lua_next(lua, index) != 0)
                {
                    if (slot >= bonuses.size())
                        throw std::runtime_error(std::format("cannot add more than {} skill bonuses", bonuses.size()));
                    bonuses[slot++] = { readField<ESM::RefId>(lua, -2), checkInteger<int>(lua, -1) };
                    lua_pop(lua, 1);
                }
            }
        }

        using AttributeMap = std::map<ESM::RefId, ESM::Race::AttributeValues>;

        void setAttribute(AttributeMap& values, const ESM::RefId& id, lua_State* lua, int index)
        {
            if (lua_isnil(lua, index))
                values.erase(id);
            else if (const auto* other = testView<IndexedMutableRaceAttributes>(lua, index))
            {
                const auto& source = other->mRace.find().mData.mAttributeValues;
                if (const auto it = source.find(other->mAttribute); it != source.end())
                    values[id] = it->second;
                else
                    values.erase(id);
            }
            else
            {
                const DraftTable table(lua, index);
                auto& value = values[id];
                value.mFemale = table.get<int>("female").value_or(0);
                value.mMale = table.get<int>("male").value_or(0);
            }
        }

        void setAttributes(ESM::Race& race, lua_State* lua, int index)
        {
            auto& attributes = race.mData.mAttributeValues;
            if (const auto* other = testView<MutableRaceAttributes>(lua, index))
                attributes = other->find();
            else
            {
                attributes.clear();
                if (lua_isnil(lua, index))
                    return;
                const DraftTable table(lua, index);
                lua_pushnil(lua);
                while (lua_next(lua, index) != 0)
                {
                    const auto id = readField<ESM::RefId>(lua, -2);
                    if (!id.empty())
                        setAttribute(attributes, id, lua, lua_gettop(lua));
                    lua_pop(lua, 1);
                }
            }
        }

        void addWritableHeightWeight(lua_State* lua)
        {
            beginView<RaceHeightWeight>(lua);
            setFunction<+[](lua_State* state) -> int {
                const auto& value = checkView<RaceHeightWeight>(state);
                const auto sex = checkString(state, 2);
                if (sex == "male" || sex == "female")
                    lua_pushnumber(state, value.get(sex == "male"));
                else
                    lua_pushnil(state);
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& value = checkView<RaceHeightWeight>(state);
                const auto sex = checkString(state, 2);
                if (sex != "male" && sex != "female")
                    throw std::runtime_error("Unknown race property");
                value.set(sex == "male", Types::readFinite<float>(state, 3));
                return 0;
            }>(lua, "__newindex");
            lua_pop(lua, 1);
        }

        void addWritableSpells(lua_State* lua)
        {
            beginView<RaceSpells>(lua);
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(state, static_cast<int>(checkView<RaceSpells>(state).find().size()));
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& spells = checkView<RaceSpells>(state).find();
                const auto slot = checkInteger<unsigned>(state, 2);
                LuaUtil::pushRefId(state, slot > 0 && slot <= spells.size() ? spells[slot - 1] : ESM::RefId{});
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& spells = checkView<RaceSpells>(state).find();
                const auto slot = checkInteger<unsigned>(state, 2);
                if (slot == 0 || slot > spells.size() + 1)
                    throw std::runtime_error("index out of range");
                if (lua_isnil(state, 3))
                {
                    if (slot <= spells.size())
                        spells.erase(spells.begin() + slot - 1);
                }
                else if (slot == spells.size() + 1)
                    spells.push_back(readField<ESM::RefId>(state, 3));
                else
                    spells[slot - 1] = readField<ESM::RefId>(state, 3);
                return 0;
            }>(lua, "__newindex");
            finishArrayView(lua);
        }

        void addWritableSkills(lua_State* lua)
        {
            beginView<RaceSkills>(lua);
            setFunction<+[](lua_State* state) -> int {
                const auto& bonuses = checkView<RaceSkills>(state).find();
                const auto id = readField<ESM::RefId>(state, 2);
                if (!id.empty())
                {
                    for (const auto& bonus : bonuses)
                    {
                        if (bonus.mSkill == id)
                        {
                            lua_pushinteger(state, bonus.mBonus);
                            return 1;
                        }
                    }
                }
                lua_pushnil(state);
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& bonuses = checkView<RaceSkills>(state).find();
                const auto id = readField<ESM::RefId>(state, 2);
                if (id.empty())
                    return 0;
                if (lua_isnil(state, 3))
                {
                    for (auto& bonus : bonuses)
                        if (bonus.mSkill == id)
                            bonus = {};
                    return 0;
                }
                const int value = checkInteger<int>(state, 3);
                bool set = false;
                ESM::Race::SkillBonus* empty = nullptr;
                for (auto& bonus : bonuses)
                {
                    if (bonus.mSkill == id)
                    {
                        if (set)
                            bonus = {};
                        else
                        {
                            bonus.mBonus = value;
                            set = true;
                        }
                    }
                    else if (bonus.mSkill.empty())
                        empty = &bonus;
                }
                if (!set)
                {
                    if (!empty)
                        throw std::runtime_error(std::format("cannot add more than {} skill bonuses", bonuses.size()));
                    *empty = { id, value };
                }
                return 0;
            }>(lua, "__newindex");
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(state, 0);
                pushFunction<+[](lua_State* iter) -> int {
                    const auto& bonuses = checkView<RaceSkills>(iter).find();
                    auto slot = static_cast<size_t>(lua_tointeger(iter, lua_upvalueindex(1)));
                    while (slot < bonuses.size())
                    {
                        const auto& bonus = bonuses[slot++];
                        if (!bonus.mSkill.empty())
                        {
                            lua_pushinteger(iter, static_cast<int>(slot));
                            lua_replace(iter, lua_upvalueindex(1));
                            LuaUtil::pushRefId(iter, bonus.mSkill);
                            lua_pushinteger(iter, bonus.mBonus);
                            return 2;
                        }
                    }
                    return 0;
                }>(state, 1);
                lua_pushvalue(state, 1);
                lua_pushnil(state);
                return 3;
            }>(lua, "__pairs");
            lua_pop(lua, 1);
        }

        void addWritableAttributes(lua_State* lua)
        {
            beginView<IndexedMutableRaceAttributes>(lua);
            setFunction<+[](lua_State* state) -> int {
                const auto& value = checkView<IndexedMutableRaceAttributes>(state);
                const auto key = checkString(state, 2);
                const auto& map = value.mRace.find().mData.mAttributeValues;
                const auto it = map.find(value.mAttribute);
                if (it != map.end() && (key == "male" || key == "female"))
                    lua_pushinteger(state, key == "male" ? it->second.mMale : it->second.mFemale);
                else
                    lua_pushnil(state);
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& value = checkView<IndexedMutableRaceAttributes>(state);
                const auto key = checkString(state, 2);
                if (key != "male" && key != "female")
                    throw std::runtime_error("Unknown race attribute property");
                const auto number = checkInteger<int>(state, 3);
                auto& data = value.mRace.find().mData.mAttributeValues[value.mAttribute];
                (key == "male" ? data.mMale : data.mFemale) = number;
                return 0;
            }>(lua, "__newindex");
            lua_pop(lua, 1);

            beginView<MutableRaceAttributes>(lua);
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(state, static_cast<int>(checkView<MutableRaceAttributes>(state).find().size()));
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& attributes = checkView<MutableRaceAttributes>(state);
                const auto id = readField<ESM::RefId>(state, 2);
                if (id.empty())
                    lua_pushnil(state);
                else
                    pushView(state, IndexedMutableRaceAttributes{ attributes.mRace, id });
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& attributes = checkView<MutableRaceAttributes>(state);
                const auto id = readField<ESM::RefId>(state, 2);
                if (!id.empty())
                    setAttribute(attributes.find(), id, state, 3);
                return 0;
            }>(lua, "__newindex");
            setFunction<+[](lua_State* state) -> int {
                pushFunction<+[](lua_State* iter) -> int {
                    const auto& attributes = checkView<MutableRaceAttributes>(iter);
                    const auto& map = attributes.find();
                    auto it = map.begin();
                    if (!lua_isnil(iter, 2))
                    {
                        it = map.find(readField<ESM::RefId>(iter, 2));
                        if (it != map.end())
                            ++it;
                    }
                    if (it == map.end())
                        return 0;
                    LuaUtil::pushRefId(iter, it->first);
                    pushView(iter, IndexedMutableRaceAttributes{ attributes.mRace, it->first });
                    return 2;
                }>(state);
                lua_pushvalue(state, 1);
                lua_pushnil(state);
                return 3;
            }>(lua, "__pairs");
            lua_pop(lua, 1);
        }

        void addReadOnlyAttributes(lua_State* lua)
        {
            beginView<RaceAttributes>(lua);
            setFunction<+[](lua_State* state) -> int {
                const auto& race = checkView<RaceAttributes>(state).mRace->mData;
                const auto id = readField<ESM::RefId>(state, 2);
                const auto& store = MWBase::Environment::get().getESMStore()->get<ESM::Attribute>();
                if (store.search(id))
                    pushSexValues(state, race.getAttribute(id, true), race.getAttribute(id, false));
                else
                    lua_pushnil(state);
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(state, 0);
                pushFunction<+[](lua_State* iter) -> int {
                    const auto& race = checkView<RaceAttributes>(iter).mRace->mData;
                    const auto& store = MWBase::Environment::get().getESMStore()->get<ESM::Attribute>();
                    const auto slot = static_cast<size_t>(lua_tointeger(iter, lua_upvalueindex(1)));
                    if (slot >= store.getSize())
                        return 0;
                    const auto id = std::next(store.begin(), static_cast<std::ptrdiff_t>(slot))->mId;
                    lua_pushinteger(iter, static_cast<int>(slot + 1));
                    lua_replace(iter, lua_upvalueindex(1));
                    LuaUtil::pushRefId(iter, id);
                    pushSexValues(iter, race.getAttribute(id, true), race.getAttribute(id, false));
                    return 2;
                }>(state, 1);
                lua_pushvalue(state, 1);
                lua_pushnil(state);
                return 3;
            }>(lua, "__pairs");
            lua_pop(lua, 1);
        }

        template <class View, auto Set>
        void addRaceView(Types::RecordFields<ESM::Race, true>& record, const char* key)
        {
            record.stackProperty<[](lua_State* lua, const MutableRecord<ESM::Race>& value) {
                pushView(lua, View{ value });
            },
                [](lua_State* lua, MutableRecord<ESM::Race>& value, int index) { Set(value.find(), lua, index); }>(key);
        }

        template <HeightWeight Part, bool Writable>
        void addRaceHeightWeight(Types::RecordFields<ESM::Race, Writable>& record, const char* key)
        {
            if constexpr (Writable)
                record.template stackProperty<[](lua_State* lua, const MutableRecord<ESM::Race>& value) {
                    pushView(lua, RaceHeightWeight{ value, Part });
                },
                    [](lua_State* lua, MutableRecord<ESM::Race>& value, int index) {
                        setHeightWeight(value.find(), Part, lua, index);
                    }>(key);
            else
                record.template stackProperty<[](lua_State* lua, const RecordValue<ESM::Race>& value) {
                    pushSexValues(lua, RaceHeightWeight::get(*value.mRecord, Part, true),
                        RaceHeightWeight::get(*value.mRecord, Part, false));
                }>(key);
        }

        template <bool Writable>
        void addRaceType(lua_State* lua)
        {
            using Race = ESM::Race;
            Types::RecordFields<Race, Writable> record(lua, "ESM3_Race");
            record.idProperty(false);
            record.template field<&Race::mName>("name");
            record.template field<&Race::mDescription>("description");
            record.template flag<Race::Playable, &Race::mData, &Race::RADTstruct::mFlags>("isPlayable");
            record.template flag<Race::Beast, &Race::mData, &Race::RADTstruct::mFlags>("isBeast");
            addRaceHeightWeight<HeightWeight::Height>(record, "height");
            addRaceHeightWeight<HeightWeight::Weight>(record, "weight");
            if constexpr (Writable)
            {
                addRaceView<RaceSpells, setSpells>(record, "spells");
                addRaceView<RaceSkills, setSkills>(record, "skills");
                addRaceView<MutableRaceAttributes, setAttributes>(record, "attributes");
                addWritableHeightWeight(lua);
                addWritableSpells(lua);
                addWritableSkills(lua);
                addWritableAttributes(lua);
            }
            else
            {
                record.template stackProperty<[](lua_State* state, const RecordValue<Race>& value) {
                    pushReadOnlyRefIdTable(state, value.mRecord->mPowers.mList);
                }>("spells");
                record.template stackProperty<[](lua_State* state, const RecordValue<Race>& value) {
                    lua_createtable(state, 0, static_cast<int>(value.mRecord->mData.mBonus.size()));
                    for (const auto& bonus : value.mRecord->mData.mBonus)
                    {
                        if (!bonus.mSkill.empty())
                        {
                            LuaUtil::pushRefId(state, bonus.mSkill);
                            lua_pushinteger(state, bonus.mBonus);
                            lua_rawset(state, -3);
                        }
                    }
                }>("skills");
                record.template stackProperty<[](lua_State* state, const RecordValue<Race>& value) {
                    pushView(state, RaceAttributes{ value.mRecord });
                }>("attributes");
                addReadOnlyAttributes(lua);
            }
            record.finish();
        }
    }

    ESM::Race tableToRace(lua_State* lua, int index)
    {
        const DraftTable draft(lua, index);
        auto race = draft.fromTemplate<ESM::Race>();
        draft.assign("name", race.mName);
        draft.assign("description", race.mDescription);
        draft.flag("isPlayable", race.mData.mFlags, ESM::Race::Playable);
        draft.flag("isBeast", race.mData.mFlags, ESM::Race::Beast);
        draft.withField("spells", [&](lua_State* state, int field) { setSpells(race, state, field); });
        draft.withField("skills", [&](lua_State* state, int field) { setSkills(race, state, field); });
        draft.withField(
            "height", [&](lua_State* state, int field) { setHeightWeight(race, HeightWeight::Height, state, field); });
        draft.withField(
            "weight", [&](lua_State* state, int field) { setHeightWeight(race, HeightWeight::Weight, state, field); });
        draft.withField("attributes", [&](lua_State* state, int field) { setAttributes(race, state, field); });
        return race;
    }

    void addMutableRaceType(lua_State* lua)
    {
        addRaceType<true>(lua);
    }

    void pushRaceRecordBindings(lua_State* lua)
    {
        lua_newtable(lua);
        addRecordFunctionBinding<ESM::Race>(lua);
        addRaceType<false>(lua);
        LuaUtil::wrapReadOnly(lua);
    }
}
