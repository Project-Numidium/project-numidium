#include "dialoguebindings.hpp"
#include "nativefunction.hpp"

#include "collectionbindings.hpp"
#include "context.hpp"
#include "recordstore.hpp"
#include "types/nativerecord.hpp"

#include "apps/numidium/mwbase/environment.hpp"
#include "apps/numidium/mwworld/esmstore.hpp"
#include "apps/numidium/mwworld/store.hpp"

#include <components/esm3/loaddial.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/vfs/pathutil.hpp>

namespace
{
    using namespace LuaUtil::Binding;
    using MWLua::Types::beginView;
    using MWLua::Types::checkView;
    using MWLua::Types::finishArrayView;
    using MWLua::Types::pushView;

    std::vector<const ESM::Dialogue*> makeIndex(const MWWorld::Store<ESM::Dialogue>& store, ESM::Dialogue::Type type)
    {
        std::vector<const ESM::Dialogue*> result;
        for (const ESM::Dialogue& v : store)
            if (v.mType == type)
                result.push_back(&v);
        return result;
    }

    template <ESM::Dialogue::Type type>
    class FilteredDialogueStore
    {
        const MWWorld::Store<ESM::Dialogue>& mDialogueStore;
        std::vector<const ESM::Dialogue*> mIndex;

    public:
        explicit FilteredDialogueStore(const MWWorld::Store<ESM::Dialogue>& store)
            : mDialogueStore(store)
            , mIndex{ makeIndex(store, type) }
        {
        }

        const ESM::Dialogue* search(const ESM::RefId& id) const
        {
            const ESM::Dialogue* dialogue = mDialogueStore.search(id);
            if (dialogue != nullptr && dialogue->mType == type)
                return dialogue;
            return nullptr;
        }

        const ESM::Dialogue* at(std::size_t index) const
        {
            if (index >= mIndex.size())
                return nullptr;
            return mIndex[index];
        }

        std::size_t getSize() const { return mIndex.size(); }
    };

    template <ESM::Dialogue::Type filter>
    void prepareBindingsForDialogueRecordStores(lua_State* lua)
    {
        using StoreT = FilteredDialogueStore<filter>;

        beginView<StoreT>(lua);
        setFunction<+[](lua_State* state) -> int {
            const auto& store = checkView<StoreT>(state);
            pushString(
                state, std::format("{{{} ESM3_Dialogue_Type{} records}}", store.getSize(), static_cast<int>(filter)));
            return 1;
        }>(lua, "__tostring");
        setFunction<+[](lua_State* state) -> int {
            lua_pushinteger(state, static_cast<int>(checkView<StoreT>(state).getSize()));
            return 1;
        }>(lua, "__len");
        setFunction<+[](lua_State* state) -> int {
            const auto& store = checkView<StoreT>(state);
            MWLua::pushNativeRecord(state, MWLua::findRecord(state, 2, store));
            return 1;
        }>(lua, "__index");
        finishArrayView(lua);
        pushView(lua, StoreT{ MWBase::Environment::get().getESMStore()->get<ESM::Dialogue>() });
        lua_setfield(lua, -2, "records");
    }

    struct DialogueInfos
    {
        const ESM::Dialogue& mDialogue;
    };

    void prepareBindingsForDialogueRecord(lua_State* lua)
    {
        MWLua::Types::RecordFields<ESM::Dialogue, false> record(lua, "ESM3_Dialogue");
        record.idProperty(true);
        record.field<&ESM::Dialogue::mStringId>("name");
        record.property<[](const ESM::Dialogue& rec) -> std::optional<std::string_view> {
            if (rec.mType == ESM::Dialogue::Type::Journal)
            {
                for (const auto& info : rec.mInfo)
                    if (info.mQuestStatus == ESM::DialInfo::QuestStatus::QS_Name)
                        return info.mResponse;
            }
            return {};
        }>("questName");
        record.stackProperty<[](lua_State* state, const MWLua::RecordValue<ESM::Dialogue>& value) {
            pushView(state, DialogueInfos{ *value.mRecord });
        }>("infos");
        record.finish();
    }

    void prepareBindingsForDialogueRecordInfoList(lua_State* lua)
    {
        beginView<DialogueInfos>(lua);
        setFunction<+[](lua_State* state) -> int {
            const auto& dialogue = checkView<DialogueInfos>(state).mDialogue;
            pushString(state,
                std::format(
                    "{{{} ESM3_Dialogue[{}] info elements}}", dialogue.mInfo.size(), dialogue.mId.toDebugString()));
            return 1;
        }>(lua, "__tostring");
        setFunction<+[](lua_State* state) -> int {
            lua_pushinteger(state, static_cast<int>(checkView<DialogueInfos>(state).mDialogue.mInfo.size()));
            return 1;
        }>(lua, "__len");
        setFunction<+[](lua_State* state) -> int {
            const auto& infos = checkView<DialogueInfos>(state).mDialogue.mInfo;
            const auto index = checkInteger<size_t>(state, 2);
            MWLua::pushNativeRecord(state,
                index > 0 && index <= infos.size() ? &*std::next(infos.begin(), static_cast<std::ptrdiff_t>(index - 1))
                                                   : nullptr);
            return 1;
        }>(lua, "__index");
        finishArrayView(lua);
    }

    void prepareBindingsForDialogueRecordInfoListElement(lua_State* lua)
    {
        MWLua::Types::RecordFields<ESM::DialInfo, false> record(lua, "ESM3_Dialogue_Info");
        record.idProperty(true);
        record.property<[](const ESM::DialInfo& rec) -> std::string_view { return rec.mResponse; }>("text");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<int> {
            if (rec.mData.mType != ESM::Dialogue::Type::Journal)
            {
                return std::nullopt;
            }
            return rec.mData.mJournalIndex;
        }>("questStage");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<bool> {
            if (rec.mData.mType != ESM::Dialogue::Type::Journal)
            {
                return std::nullopt;
            }
            return (rec.mQuestStatus == ESM::DialInfo::QuestStatus::QS_Finished);
        }>("isQuestFinished");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<bool> {
            if (rec.mData.mType != ESM::Dialogue::Type::Journal)
            {
                return std::nullopt;
            }
            return (rec.mQuestStatus == ESM::DialInfo::QuestStatus::QS_Restart);
        }>("isQuestRestart");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<bool> {
            if (rec.mData.mType != ESM::Dialogue::Type::Journal)
            {
                return std::nullopt;
            }
            return (rec.mQuestStatus == ESM::DialInfo::QuestStatus::QS_Name);
        }>("isQuestName");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<std::string> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal || rec.mActor.empty())
            {
                return std::nullopt;
            }
            return rec.mActor.serializeText();
        }>("filterActorId");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<std::string> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal || rec.mRace.empty())
            {
                return std::nullopt;
            }
            return rec.mRace.serializeText();
        }>("filterActorRace");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<std::string> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal || rec.mClass.empty())
            {
                return std::nullopt;
            }
            return rec.mClass.serializeText();
        }>("filterActorClass");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<std::string> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal || rec.mFaction.empty())
            {
                return std::nullopt;
            }
            if (rec.mFactionLess)
            {
                return std::optional<std::string>("");
            }
            return rec.mFaction.serializeText();
        }>("filterActorFaction");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<int64_t> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal || rec.mData.mRank == -1)
            {
                return std::nullopt;
            }
            return LuaUtil::toLuaIndex(rec.mData.mRank);
        }>("filterActorFactionRank");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<std::string> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal || rec.mCell.empty())
            {
                return std::nullopt;
            }
            return rec.mCell.serializeText();
        }>("filterPlayerCell");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<int> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal)
            {
                return std::nullopt;
            }
            return rec.mData.mDisposition;
        }>("filterActorDisposition");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<std::string_view> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal || rec.mData.mGender == -1)
            {
                return std::nullopt;
            }
            return std::optional<std::string_view>(rec.mData.mGender == 0 ? "male" : "female");
        }>("filterActorGender");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<std::string> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal || rec.mPcFaction.empty())
            {
                return std::nullopt;
            }
            return rec.mPcFaction.serializeText();
        }>("filterPlayerFaction");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<int64_t> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal || rec.mData.mPCrank == -1)
            {
                return std::nullopt;
            }
            return LuaUtil::toLuaIndex(rec.mData.mPCrank);
        }>("filterPlayerFactionRank");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<std::string> {
            if (rec.mData.mType == ESM::Dialogue::Type::Journal || rec.mSound.empty())
            {
                return std::nullopt;
            }
            return Misc::ResourceHelpers::correctSoundPath(VFS::Path::Normalized(rec.mSound)).value();
        }>("sound");
        record.property<[](const ESM::DialInfo& rec) -> std::optional<std::string_view> {
            if (rec.mResultScript.empty())
            {
                return std::nullopt;
            }
            return std::optional<std::string_view>(rec.mResultScript);
        }>("resultScript");
        record.stackProperty<[](lua_State* state, const MWLua::RecordValue<ESM::DialInfo>& value) {
            const auto& rec = *value.mRecord;
            if (rec.mData.mType == ESM::Dialogue::Type::Journal)
            {
                lua_pushnil(state);
                return;
            }
            lua_createtable(state, static_cast<int>(rec.mSelects.size()), 0);
            int slot = 1;
            for (const auto& condition : rec.mSelects)
            {
                MWLua::pushNativeRecord(state, &condition);
                lua_rawseti(state, -2, slot++);
            }
        }>("conditions");
        record.finish();
    }

    void prepareBindingsForDialogueConditions(lua_State* lua)
    {
        MWLua::Types::RecordFields<ESM::DialogueCondition, false> record(lua, "ESM3_Dialogue_Info_Condition");
        record.property<[](const ESM::DialogueCondition& condition) -> int { return condition.mFunction; }>("type");
        record.property<[](const ESM::DialogueCondition& condition) -> int { return condition.mComparison; }>(
            "operator");
        record.property<[](const ESM::DialogueCondition& condition) -> double {
            return std::visit([](auto value) -> double { return value; }, condition.mValue);
        }>("value");
        record.property<[](const ESM::DialogueCondition& condition) -> ESM::RefId {
            switch (condition.mFunction)
            {
                case ESM::DialogueCondition::Function::Function_Journal:
                case ESM::DialogueCondition::Function::Function_Item:
                case ESM::DialogueCondition::Function::Function_Dead:
                case ESM::DialogueCondition::Function::Function_NotId:
                case ESM::DialogueCondition::Function::Function_NotFaction:
                case ESM::DialogueCondition::Function::Function_NotClass:
                case ESM::DialogueCondition::Function::Function_NotRace:
                    return ESM::StringRefId(condition.mVariable);
                default:
                    return {};
            }
        }>("recordId");
        record.property<[](const ESM::DialogueCondition& condition) -> std::optional<std::string> {
            switch (condition.mFunction)
            {
                case ESM::DialogueCondition::Function::Function_Global:
                case ESM::DialogueCondition::Function::Function_Local:
                case ESM::DialogueCondition::Function::Function_NotLocal:
                    return Misc::StringUtils::lowerCase(condition.mVariable);
                default:
                    return {};
            }
        }>("variableName");
        record.property<[](const ESM::DialogueCondition& condition) -> std::optional<std::string_view> {
            if (condition.mFunction == ESM::DialogueCondition::Function::Function_NotCell)
                return condition.mVariable;
            return {};
        }>("cellName");
        record.finish();
    }

    void prepareBindingsForDialogueRecords(lua_State* lua)
    {
        prepareBindingsForDialogueRecord(lua);
        prepareBindingsForDialogueRecordInfoList(lua);
        prepareBindingsForDialogueRecordInfoListElement(lua);
        prepareBindingsForDialogueConditions(lua);
    }
}

namespace MWLua
{
    void pushCoreDialogueBindings(lua_State* lua)
    {
        lua_newtable(lua);
        const auto add = [lua]<ESM::Dialogue::Type type>(const char* name) {
            lua_newtable(lua);
            prepareBindingsForDialogueRecordStores<type>(lua);
            LuaUtil::wrapReadOnly(lua, true);
            lua_setfield(lua, -2, name);
        };
        add.operator()<ESM::Dialogue::Type::Journal>("journal");
        add.operator()<ESM::Dialogue::Type::Topic>("topic");
        add.operator()<ESM::Dialogue::Type::Greeting>("greeting");
        add.operator()<ESM::Dialogue::Type::Persuasion>("persuasion");
        add.operator()<ESM::Dialogue::Type::Voice>("voice");

        prepareBindingsForDialogueRecords(lua);

        Native::constants<ESM::DialogueCondition::Comparison>(lua, "CONDITION_OPERATOR",
            {
                { "Equal", ESM::DialogueCondition::Comparison::Comp_Eq },
                { "NotEqual", ESM::DialogueCondition::Comparison::Comp_Ne },
                { "Greater", ESM::DialogueCondition::Comparison::Comp_Gt },
                { "GreaterEqual", ESM::DialogueCondition::Comparison::Comp_Ge },
                { "Less", ESM::DialogueCondition::Comparison::Comp_Ls },
                { "LessEqual", ESM::DialogueCondition::Comparison::Comp_Le },
            });
        Native::constants<ESM::DialogueCondition::Function>(lua, "CONDITION_TYPE",
            {
                { "FacReactionLowest", ESM::DialogueCondition::Function::Function_FacReactionLowest },
                { "FacReactionHighest", ESM::DialogueCondition::Function::Function_FacReactionHighest },
                { "RankRequirement", ESM::DialogueCondition::Function::Function_RankRequirement },
                { "Reputation", ESM::DialogueCondition::Function::Function_Reputation },
                { "HealthPercent", ESM::DialogueCondition::Function::Function_Health_Percent },
                { "PcReputation", ESM::DialogueCondition::Function::Function_PcReputation },
                { "PcLevel", ESM::DialogueCondition::Function::Function_PcLevel },
                { "PcHealthPercent", ESM::DialogueCondition::Function::Function_PcHealthPercent },
                { "PcMagicka", ESM::DialogueCondition::Function::Function_PcMagicka },
                { "PcFatigue", ESM::DialogueCondition::Function::Function_PcFatigue },
                { "PcStrength", ESM::DialogueCondition::Function::Function_PcStrength },
                { "PcBlock", ESM::DialogueCondition::Function::Function_PcBlock },
                { "PcArmorer", ESM::DialogueCondition::Function::Function_PcArmorer },
                { "PcMediumArmor", ESM::DialogueCondition::Function::Function_PcMediumArmor },
                { "PcHeavyArmor", ESM::DialogueCondition::Function::Function_PcHeavyArmor },
                { "PcBluntWeapon", ESM::DialogueCondition::Function::Function_PcBluntWeapon },
                { "PcLongBlade", ESM::DialogueCondition::Function::Function_PcLongBlade },
                { "PcAxe", ESM::DialogueCondition::Function::Function_PcAxe },
                { "PcSpear", ESM::DialogueCondition::Function::Function_PcSpear },
                { "PcAthletics", ESM::DialogueCondition::Function::Function_PcAthletics },
                { "PcEnchant", ESM::DialogueCondition::Function::Function_PcEnchant },
                { "PcDestruction", ESM::DialogueCondition::Function::Function_PcDestruction },
                { "PcAlteration", ESM::DialogueCondition::Function::Function_PcAlteration },
                { "PcIllusion", ESM::DialogueCondition::Function::Function_PcIllusion },
                { "PcConjuration", ESM::DialogueCondition::Function::Function_PcConjuration },
                { "PcMysticism", ESM::DialogueCondition::Function::Function_PcMysticism },
                { "PcRestoration", ESM::DialogueCondition::Function::Function_PcRestoration },
                { "PcAlchemy", ESM::DialogueCondition::Function::Function_PcAlchemy },
                { "PcUnarmored", ESM::DialogueCondition::Function::Function_PcUnarmored },
                { "PcSecurity", ESM::DialogueCondition::Function::Function_PcSecurity },
                { "PcSneak", ESM::DialogueCondition::Function::Function_PcSneak },
                { "PcAcrobatics", ESM::DialogueCondition::Function::Function_PcAcrobatics },
                { "PcLightArmor", ESM::DialogueCondition::Function::Function_PcLightArmor },
                { "PcShortBlade", ESM::DialogueCondition::Function::Function_PcShortBlade },
                { "PcMarksman", ESM::DialogueCondition::Function::Function_PcMarksman },
                { "PcMercantile", ESM::DialogueCondition::Function::Function_PcMercantile },
                { "PcSpeechcraft", ESM::DialogueCondition::Function::Function_PcSpeechcraft },
                { "PcHandToHand", ESM::DialogueCondition::Function::Function_PcHandToHand },
                { "PcGender", ESM::DialogueCondition::Function::Function_PcGender },
                { "PcExpelled", ESM::DialogueCondition::Function::Function_PcExpelled },
                { "PcCommonDisease", ESM::DialogueCondition::Function::Function_PcCommonDisease },
                { "PcBlightDisease", ESM::DialogueCondition::Function::Function_PcBlightDisease },
                { "PcClothingModifier", ESM::DialogueCondition::Function::Function_PcClothingModifier },
                { "PcCrimeLevel", ESM::DialogueCondition::Function::Function_PcCrimeLevel },
                { "SameGender", ESM::DialogueCondition::Function::Function_SameSex },
                { "SameRace", ESM::DialogueCondition::Function::Function_SameRace },
                { "SameFaction", ESM::DialogueCondition::Function::Function_SameFaction },
                { "FactionRankDifference", ESM::DialogueCondition::Function::Function_FactionRankDifference },
                { "Detected", ESM::DialogueCondition::Function::Function_Detected },
                { "Alarmed", ESM::DialogueCondition::Function::Function_Alarmed },
                { "Choice", ESM::DialogueCondition::Function::Function_Choice },
                { "PcIntelligence", ESM::DialogueCondition::Function::Function_PcIntelligence },
                { "PcWillpower", ESM::DialogueCondition::Function::Function_PcWillpower },
                { "PcAgility", ESM::DialogueCondition::Function::Function_PcAgility },
                { "PcSpeed", ESM::DialogueCondition::Function::Function_PcSpeed },
                { "PcEndurance", ESM::DialogueCondition::Function::Function_PcEndurance },
                { "PcPersonality", ESM::DialogueCondition::Function::Function_PcPersonality },
                { "PcLuck", ESM::DialogueCondition::Function::Function_PcLuck },
                { "PcCorprus", ESM::DialogueCondition::Function::Function_PcCorprus },
                { "Weather", ESM::DialogueCondition::Function::Function_Weather },
                { "PcVampire", ESM::DialogueCondition::Function::Function_PcVampire },
                { "Level", ESM::DialogueCondition::Function::Function_Level },
                { "Attacked", ESM::DialogueCondition::Function::Function_Attacked },
                { "TalkedToPc", ESM::DialogueCondition::Function::Function_TalkedToPc },
                { "PcHealth", ESM::DialogueCondition::Function::Function_PcHealth },
                { "CreatureTarget", ESM::DialogueCondition::Function::Function_CreatureTarget },
                { "FriendHit", ESM::DialogueCondition::Function::Function_FriendHit },
                { "Fight", ESM::DialogueCondition::Function::Function_Fight },
                { "Hello", ESM::DialogueCondition::Function::Function_Hello },
                { "Alarm", ESM::DialogueCondition::Function::Function_Alarm },
                { "Flee", ESM::DialogueCondition::Function::Function_Flee },
                { "ShouldAttack", ESM::DialogueCondition::Function::Function_ShouldAttack },
                { "Werewolf", ESM::DialogueCondition::Function::Function_Werewolf },
                { "PcWerewolfKills", ESM::DialogueCondition::Function::Function_PcWerewolfKills },
                { "Global", ESM::DialogueCondition::Function::Function_Global },
                { "Local", ESM::DialogueCondition::Function::Function_Local },
                { "Journal", ESM::DialogueCondition::Function::Function_Journal },
                { "Item", ESM::DialogueCondition::Function::Function_Item },
                { "Dead", ESM::DialogueCondition::Function::Function_Dead },
                { "NotId", ESM::DialogueCondition::Function::Function_NotId },
                { "NotFaction", ESM::DialogueCondition::Function::Function_NotFaction },
                { "NotClass", ESM::DialogueCondition::Function::Function_NotClass },
                { "NotRace", ESM::DialogueCondition::Function::Function_NotRace },
                { "NotCell", ESM::DialogueCondition::Function::Function_NotCell },
                { "NotLocal", ESM::DialogueCondition::Function::Function_NotLocal },
            });

        LuaUtil::wrapReadOnly(lua);
    }
}
