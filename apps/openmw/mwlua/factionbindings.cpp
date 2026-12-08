#include "factionbindings.hpp"

#include "idcollectionbindings.hpp"
#include "recordstore.hpp"
#include "types/nativerecord.hpp"

#include <components/esm3/loadfact.hpp>

#include "../mwbase/dialoguemanager.hpp"
#include "../mwbase/environment.hpp"

namespace MWLua
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using Types::DraftTable;
        using Types::readField;

        struct FactionRank : ESM::RankData
        {
            std::string mName;
            ESM::RefId mFactionId;
            size_t mIndex;
        };

        struct MutableFactionRank
        {
            MutableRecord<ESM::Faction> mFaction;
            size_t mIndex;

            ESM::RankData& find() { return mFaction.find().mData.mRankData[mIndex]; }
            const ESM::RankData& find() const { return mFaction.find().mData.mRankData[mIndex]; }
        };

        struct RankAttributes
        {
            MutableFactionRank mRank;
        };

        struct FactionRanks
        {
            MutableRecord<ESM::Faction> mFaction;
        };

        struct FactionReactions
        {
            MutableRecord<ESM::Faction> mFaction;
        };

        template <size_t N>
        struct FactionIds
        {
            using Ids = std::array<ESM::RefId, N>;
            MutableRecord<ESM::Faction> mFaction;
            Ids ESM::Faction::FADTstruct::* mMember;

            Ids& find() { return mFaction.find().mData.*mMember; }
            const Ids& find() const { return mFaction.find().mData.*mMember; }
        };

        using Types::beginView;
        using Types::checkView;
        using Types::finishArrayView;
        using Types::pushView;
        using Types::testView;

        size_t readArray(lua_State* lua, int index)
        {
            if (!lua_istable(lua, index))
                throw std::runtime_error("Expected a faction array");
            return lua_objlen(lua, index);
        }

        void getSlot(lua_State* lua, int table, size_t slot)
        {
            lua_pushinteger(lua, static_cast<int>(LuaUtil::toLuaIndex(slot)));
            lua_gettable(lua, table);
        }

        void setRankAttributes(ESM::RankData& data, lua_State* lua, int index)
        {
            if (const auto* view = testView<RankAttributes>(lua, index))
            {
                const auto& source = view->mRank.find();
                data.mAttribute1 = source.mAttribute1;
                data.mAttribute2 = source.mAttribute2;
                return;
            }
            const size_t length = lua_isnil(lua, index) ? 0 : readArray(lua, index);
            data.mAttribute1 = 0;
            data.mAttribute2 = 0;
            if (length > 0)
            {
                getSlot(lua, index, 0);
                data.mAttribute1 = checkInteger<int32_t>(lua, -1);
                lua_pop(lua, 1);
            }
            if (length > 1)
            {
                getSlot(lua, index, 1);
                data.mAttribute2 = checkInteger<int32_t>(lua, -1);
                lua_pop(lua, 1);
            }
        }

        void setRank(ESM::Faction& faction, size_t slot, lua_State* lua, int index)
        {
            std::string& name = faction.mRanks[slot];
            ESM::RankData& data = faction.mData.mRankData[slot];
            if (lua_isnil(lua, index))
            {
                name.clear();
                data.blank();
            }
            else if (const auto* other = testView<MutableFactionRank>(lua, index))
            {
                name = other->mFaction.find().mRanks[other->mIndex];
                data = other->find();
            }
            else
            {
                const DraftTable table(lua, index);
                name = table.get<std::string>("name").value_or("");
                data.mPrimarySkill = table.get<int32_t>("primarySkillValue").value_or(0);
                data.mFavouredSkill = table.get<int32_t>("favouredSkillValue").value_or(0);
                data.mFactReputation = table.get<int32_t>("factionReputation").value_or(0);
                data.mAttribute1 = 0;
                data.mAttribute2 = 0;
                table.withField(
                    "attributeValues", [&](lua_State* state, int field) { setRankAttributes(data, state, field); });
            }
        }

        void setRanks(ESM::Faction& faction, lua_State* lua, int index)
        {
            if (const auto* view = testView<FactionRanks>(lua, index))
            {
                const auto& other = view->mFaction.find();
                faction.mRanks = other.mRanks;
                faction.mData.mRankData = other.mData.mRankData;
                return;
            }

            const size_t length = lua_isnil(lua, index) ? 0 : readArray(lua, index);
            for (size_t slot = 0; slot < faction.mRanks.size(); ++slot)
            {
                if (slot < length)
                    getSlot(lua, index, slot);
                else
                    lua_pushnil(lua);
                setRank(faction, slot, lua, lua_gettop(lua));
                lua_pop(lua, 1);
            }
        }

        void setReactions(std::map<ESM::RefId, int32_t>& reactions, lua_State* lua, int index)
        {
            if (const auto* view = testView<FactionReactions>(lua, index))
                reactions = view->mFaction.find().mReactions;
            else if (lua_isnil(lua, index))
                reactions.clear();
            else
            {
                if (!lua_istable(lua, index))
                    throw std::runtime_error("Expected a faction reactions table");
                reactions.clear();
                lua_pushnil(lua);
                while (lua_next(lua, index) != 0)
                {
                    const auto id = readField<ESM::RefId>(lua, -2);
                    if (!id.empty())
                        reactions[id] = checkInteger<int32_t>(lua, -1);
                    lua_pop(lua, 1);
                }
            }
        }

        template <size_t N>
        void setIds(std::array<ESM::RefId, N>& ids, lua_State* lua, int index)
        {
            if (const auto* view = testView<FactionIds<N>>(lua, index))
            {
                ids = view->find();
                return;
            }
            const size_t length = lua_isnil(lua, index) ? 0 : readArray(lua, index);
            for (size_t slot = 0; slot < ids.size(); ++slot)
            {
                if (slot < length)
                {
                    getSlot(lua, index, slot);
                    ids[slot] = readField<ESM::RefId>(lua, -1);
                    lua_pop(lua, 1);
                }
                else
                    ids[slot] = {};
            }
        }

        void addWritableRanks(lua_State* lua)
        {
            beginView<RankAttributes>(lua);
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(state, 2);
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& data = checkView<RankAttributes>(state).mRank.find();
                const auto slot = checkInteger<unsigned>(state, 2);
                if (slot == 1)
                    lua_pushinteger(state, data.mAttribute1);
                else if (slot == 2)
                    lua_pushinteger(state, data.mAttribute2);
                else
                    lua_pushnil(state);
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& data = checkView<RankAttributes>(state).mRank.find();
                const auto slot = checkInteger<unsigned>(state, 2);
                if (slot == 1)
                    data.mAttribute1 = checkInteger<int32_t>(state, 3);
                else if (slot == 2)
                    data.mAttribute2 = checkInteger<int32_t>(state, 3);
                else
                    throw std::runtime_error("index out of range");
                return 0;
            }>(lua, "__newindex");
            finishArrayView(lua);

            Types::RecordFields<ESM::RankData, true, MutableFactionRank> rank(lua, "ESM3_MutableFactionRank");
            rank.stackProperty<[](lua_State* state, const MutableFactionRank& value) {
                pushString(state, value.mFaction.find().mRanks[value.mIndex]);
            },
                [](lua_State* state, MutableFactionRank& value, int index) {
                    value.mFaction.find().mRanks[value.mIndex] = checkString(state, index);
                }>("name");
            rank.field<&ESM::RankData::mPrimarySkill>("primarySkillValue");
            rank.field<&ESM::RankData::mFavouredSkill>("favouredSkillValue");
            rank.field<&ESM::RankData::mFactReputation>("factionReputation");
            rank.stackProperty<[](lua_State* state, const MutableFactionRank& value) {
                pushView(state, RankAttributes{ value });
            },
                [](lua_State* state, MutableFactionRank& value, int index) {
                    setRankAttributes(value.find(), state, index);
                }>("attributeValues");
            rank.finish();

            beginView<FactionRanks>(lua);
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(state, static_cast<int>(checkView<FactionRanks>(state).mFaction.find().mRanks.size()));
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& value = checkView<FactionRanks>(state);
                const auto slot = checkInteger<unsigned>(state, 2);
                if (slot == 0 || slot > value.mFaction.find().mRanks.size())
                    lua_pushnil(state);
                else
                    pushView(state, MutableFactionRank{ value.mFaction, slot - 1 });
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& faction = checkView<FactionRanks>(state).mFaction.find();
                const auto slot = checkInteger<unsigned>(state, 2);
                if (slot == 0 || slot > faction.mRanks.size())
                    throw std::runtime_error("index out of range");
                setRank(faction, slot - 1, state, 3);
                return 0;
            }>(lua, "__newindex");
            finishArrayView(lua);
        }

        void addWritableReactions(lua_State* lua)
        {
            beginView<FactionReactions>(lua);
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(
                    state, static_cast<int>(checkView<FactionReactions>(state).mFaction.find().mReactions.size()));
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& reactions = checkView<FactionReactions>(state).mFaction.find().mReactions;
                const auto it = reactions.find(readField<ESM::RefId>(state, 2));
                if (it == reactions.end())
                    lua_pushnil(state);
                else
                    lua_pushinteger(state, it->second);
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& reactions = checkView<FactionReactions>(state).mFaction.find().mReactions;
                const auto id = readField<ESM::RefId>(state, 2);
                if (lua_isnil(state, 3))
                    reactions.erase(id);
                else
                    reactions[id] = checkInteger<int32_t>(state, 3);
                return 0;
            }>(lua, "__newindex");
            setFunction<+[](lua_State* state) -> int {
                pushFunction<+[](lua_State* iter) -> int {
                    const auto& reactions = checkView<FactionReactions>(iter).mFaction.find().mReactions;
                    auto it = reactions.begin();
                    if (!lua_isnil(iter, 2))
                    {
                        it = reactions.find(readField<ESM::RefId>(iter, 2));
                        if (it != reactions.end())
                            ++it;
                    }
                    if (it == reactions.end())
                        return 0;
                    LuaUtil::pushRefId(iter, it->first);
                    lua_pushinteger(iter, it->second);
                    return 2;
                }>(state);
                lua_pushvalue(state, 1);
                lua_pushnil(state);
                return 3;
            }>(lua, "__pairs");
            lua_pop(lua, 1);
        }

        template <auto Member>
        void addIdArray(Types::RecordFields<ESM::Faction, true>& record, lua_State* lua, const char* name)
        {
            using Ids = std::remove_cvref_t<decltype(std::declval<ESM::Faction>().mData.*Member)>;
            using View = FactionIds<std::tuple_size_v<Ids>>;
            beginView<View>(lua);
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(state, static_cast<int>(checkView<View>(state).find().size()));
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& ids = checkView<View>(state).find();
                const auto slot = checkInteger<unsigned>(state, 2);
                if (slot == 0 || slot > ids.size())
                    lua_pushnil(state);
                else
                    LuaUtil::pushRefId(state, ids[slot - 1]);
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& ids = checkView<View>(state).find();
                const auto slot = checkInteger<unsigned>(state, 2);
                if (slot == 0 || slot > ids.size())
                    throw std::runtime_error("index out of range");
                ids[slot - 1] = readField<ESM::RefId>(state, 3);
                return 0;
            }>(lua, "__newindex");
            finishArrayView(lua);
            record.stackProperty<[](lua_State* state, const MutableRecord<ESM::Faction>& value) {
                pushView(state, View{ value, Member });
            },
                [](lua_State* state, MutableRecord<ESM::Faction>& value, int index) {
                    setIds(value.find().mData.*Member, state, index);
                }>(name);
        }

        void addReadOnlyRank(lua_State* lua)
        {
            Types::RecordFields<FactionRank, false> rank(lua, "ESM3_FactionRank");
            rank.field<&FactionRank::mName>("name");
            rank.field<&ESM::RankData::mPrimarySkill>("primarySkillValue");
            rank.field<&ESM::RankData::mFavouredSkill>("favouredSkillValue");
            rank.field<&ESM::RankData::mFactReputation>("factionReputation");
            rank.field<&ESM::RankData::mFactReputation>("factionReaction");
            rank.stackProperty<[](lua_State* state, const RecordValue<FactionRank>& value) {
                lua_createtable(state, 2, 0);
                lua_pushinteger(state, value.mRecord->mAttribute1);
                lua_rawseti(state, -2, 1);
                lua_pushinteger(state, value.mRecord->mAttribute2);
                lua_rawseti(state, -2, 2);
            }>("attributeValues");
            rank.finish();
            luaL_getmetatable(lua, typeid(RecordValue<FactionRank>).name());
            setFunction<+[](lua_State* state) -> int {
                const auto& value = *checkView<RecordValue<FactionRank>>(state).mRecord;
                pushString(state,
                    std::format("ESM3_FactionRank[{}, {}]", value.mFactionId.toDebugString(),
                        LuaUtil::toLuaIndex(value.mIndex)));
                return 1;
            }>(lua, "__tostring");
            lua_pop(lua, 1);
        }

        template <bool Writable>
        void addFactionType(lua_State* lua)
        {
            using Faction = ESM::Faction;
            Types::RecordFields<Faction, Writable> record(lua, "ESM3_Faction");
            record.idProperty(false);
            record.template field<&Faction::mName>("name");
            record.template flag<Faction::Hidden, &Faction::mData, &Faction::FADTstruct::mFlags>("hidden");

            if constexpr (Writable)
            {
                record.template stackProperty<[](lua_State* state, const MutableRecord<Faction>& value) {
                    pushView(state, FactionRanks{ value });
                },
                    [](lua_State* state, MutableRecord<Faction>& value, int index) {
                        setRanks(value.find(), state, index);
                    }>("ranks");
                record.template stackProperty<[](lua_State* state, const MutableRecord<Faction>& value) {
                    pushView(state, FactionReactions{ value });
                },
                    [](lua_State* state, MutableRecord<Faction>& value, int index) {
                        setReactions(value.find().mReactions, state, index);
                    }>("reactions");
                addIdArray<&Faction::FADTstruct::mAttribute>(record, lua, "attributes");
                addIdArray<&Faction::FADTstruct::mSkills>(record, lua, "skills");
                addWritableRanks(lua);
                addWritableReactions(lua);
            }
            else
            {
                record.template stackProperty<[](lua_State* state, const RecordValue<Faction>& value) {
                    const auto& faction = *value.mRecord;
                    lua_createtable(state, static_cast<int>(faction.mRanks.size()), 0);
                    for (size_t slot = 0; slot < faction.mRanks.size() && !faction.mRanks[slot].empty(); ++slot)
                    {
                        pushDraft(state,
                            FactionRank{ faction.mData.mRankData[slot], faction.mRanks[slot], faction.mId, slot });
                        lua_rawseti(state, -2, static_cast<int>(LuaUtil::toLuaIndex(slot)));
                    }
                }>("ranks");
                record.template stackProperty<[](lua_State* state, const RecordValue<Faction>& value) {
                    const auto& faction = *value.mRecord;
                    lua_createtable(state, 0, static_cast<int>(faction.mReactions.size()));
                    const auto pushReactions = [state](const auto& reactions) {
                        for (const auto& [id, reaction] : reactions)
                        {
                            LuaUtil::pushRefId(state, id);
                            lua_pushinteger(state, reaction);
                            lua_rawset(state, -3);
                        }
                    };
                    pushReactions(faction.mReactions);
                    const auto* overrides
                        = MWBase::Environment::get().getDialogueManager()->getFactionReactionOverrides(faction.mId);
                    if (overrides)
                        pushReactions(*overrides);
                }>("reactions");
                record.template stackProperty<[](lua_State* state, const RecordValue<Faction>& value) {
                    pushReadOnlyRefIdTable(state, value.mRecord->mData.mAttribute);
                }>("attributes");
                record.template stackProperty<[](lua_State* state, const RecordValue<Faction>& value) {
                    pushReadOnlyRefIdTable(state, value.mRecord->mData.mSkills);
                }>("skills");
                addReadOnlyRank(lua);
            }
            record.finish();
        }
    }

    ESM::Faction tableToFaction(lua_State* lua, int index)
    {
        const DraftTable draft(lua, index);
        auto faction = draft.fromTemplate<ESM::Faction>();
        draft.assign("name", faction.mName);
        draft.flag("hidden", faction.mData.mFlags, ESM::Faction::Hidden);
        draft.withField("ranks", [&](lua_State* state, int field) { setRanks(faction, state, field); });
        draft.withField(
            "reactions", [&](lua_State* state, int field) { setReactions(faction.mReactions, state, field); });
        draft.withField(
            "attributes", [&](lua_State* state, int field) { setIds(faction.mData.mAttribute, state, field); });
        draft.withField("skills", [&](lua_State* state, int field) { setIds(faction.mData.mSkills, state, field); });
        return faction;
    }

    void addMutableFactionType(lua_State* lua)
    {
        addFactionType<true>(lua);
    }

    void pushCoreFactionBindings(lua_State* lua)
    {
        lua_newtable(lua);
        addRecordFunctionBinding<ESM::Faction>(lua);
        addFactionType<false>(lua);
        LuaUtil::wrapReadOnly(lua);
    }
}
