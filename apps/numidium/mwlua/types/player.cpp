#include "../nativefunction.hpp"
#include "types.hpp"

#include <components/esm3/loadbsgn.hpp>
#include <components/esm3/loadfact.hpp>
#include <components/lua/util.hpp>

#include "../birthsignbindings.hpp"
#include "../luamanagerimp.hpp"

#include "apps/numidium/mwbase/dialoguemanager.hpp"
#include "apps/numidium/mwbase/inputmanager.hpp"
#include "apps/numidium/mwbase/journal.hpp"
#include "apps/numidium/mwbase/mechanicsmanager.hpp"
#include "apps/numidium/mwbase/world.hpp"
#include "apps/numidium/mwbase/windowmanager.hpp"
#include "apps/numidium/mwmechanics/npcstats.hpp"
#include "apps/numidium/mwworld/class.hpp"
#include "apps/numidium/mwworld/esmstore.hpp"
#include "apps/numidium/mwworld/globals.hpp"
#include "apps/numidium/mwworld/player.hpp"

namespace MWLua
{
    struct Quests
    {
        bool mMutable = false;
    };
    struct Quest
    {
        ESM::RefId mQuestId;
        bool mMutable = false;
    };
    struct Topics
    {
    };
    struct JournalEntries
    {
    };
    struct TopicEntries
    {
        ESM::RefId mTopicId;
    };
}

template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::Quests> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::Quest> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<const MWBase::Journal*> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::Topics> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::JournalEntries> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<const MWDialogue::StampedJournalEntry*> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<const MWDialogue::Topic*> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<MWLua::TopicEntries> = true;
template <>
inline constexpr bool MWLua::Native::isUserdata<const MWDialogue::Entry*> = true;

namespace
{
    ESM::RefId toBirthSignId(MWLua::Native::Value recordOrId)
    {
        if (const auto* sign = MWLua::readBirthSign(recordOrId.lua, recordOrId.index))
            return sign->mId;
        const auto textId = recordOrId.as<std::string_view>();
        ESM::RefId id = ESM::RefId::deserializeText(textId);
        if (!MWBase::Environment::get().getESMStore()->get<ESM::BirthSign>().search(id))
            throw std::runtime_error("Failed to find birth sign: " + std::string(textId));
        return id;
    }

    ESM::RefId parseFactionId(std::string_view faction)
    {
        ESM::RefId id = ESM::RefId::deserializeText(faction);
        if (!MWBase::Environment::get().getESMStore()->get<ESM::Faction>().search(id))
            return ESM::RefId();
        return id;
    }

    const MWDialogue::Topic& getTopicDataOrThrow(const ESM::RefId& topicId, const MWBase::Journal* journal)
    {
        const auto it = journal->getTopics().find(topicId);
        if (it == journal->getTopics().end())
            throw std::runtime_error("Topic " + topicId.toDebugString() + " could not be found in the journal");
        return it->second;
    }
}

namespace MWLua
{
    static void verifyPlayer(const Object& player)
    {
        if (player.ptr() != MWBase::Environment::get().getWorld()->getPlayerPtr())
            throw std::runtime_error("The argument must be a player!");
    }

    static void verifyNpc(const MWWorld::Class& cls)
    {
        if (!cls.isNpc())
            throw std::runtime_error("The argument must be a NPC!");
    }

    template <class T>
    void beginListBinding(lua_State* lua)
    {
        luaL_newmetatable(lua, typeid(T).name());
    }

    void addJournalClassBindings(lua_State* lua, const MWBase::Journal* journal)
    {
        Native::Properties<const MWBase::Journal*> journalBindingsClass(lua);
        journalBindingsClass.setMeta("__tostring", [](const MWBase::Journal* store) {
            const size_t numberOfTopics = store->getTopics().size();
            const size_t numberOfJournalEntries = store->getEntries().size();
            return "{MWDialogue_Journal: " + std::to_string(numberOfTopics) + " topic entries, "
                + std::to_string(numberOfJournalEntries) + " journal entries}";
        });
        journalBindingsClass.add("topics", [](const MWBase::Journal* store) { return MWLua::Topics{}; });
        journalBindingsClass.add(
            "journalTextEntries", [](const MWBase::Journal* store) { return MWLua::JournalEntries{}; });
        journalBindingsClass.finish();
    }

    void addJournalClassTopicsListBindings(lua_State* lua, const MWBase::Journal* journal)
    {
        beginListBinding<Topics>(lua);
        Native::bind(lua, "__tostring", [journal](const MWLua::Topics& topicEntriesStore) {
            const size_t numberOfTopics = journal->getTopics().size();
            return "{MWDialogue_Journal_Topics: " + std::to_string(numberOfTopics) + " topics}";
        });
        Native::bind(lua, "__index",
            [journal](
                const MWLua::Topics& topicEntriesStore, std::string_view givenTopicId) -> const MWDialogue::Topic* {
                const auto it = journal->getTopics().find(ESM::RefId::deserializeText(givenTopicId));
                if (it == journal->getTopics().end())
                    return nullptr;
                return &it->second;
            });
        Native::bind(lua, "__len", [journal](const MWLua::Topics&) -> size_t { return journal->getTopics().size(); });
        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            const auto& topics = MWBase::Environment::get().getJournal()->getTopics();
            using Iter = decltype(topics.begin());
            const char* type = typeid(Iter).name();
            luaL_newmetatable(state, type);
            lua_pop(state, 1);
            LuaUtil::Binding::pushUserdata(state, type, topics.begin());
            LuaUtil::Binding::pushFunction<+[](lua_State* iter) -> int {
                auto& next = *static_cast<Iter*>(lua_touserdata(iter, lua_upvalueindex(1)));
                const auto& topics = MWBase::Environment::get().getJournal()->getTopics();
                if (next == topics.end())
                    return 0;
                LuaUtil::Binding::pushString(iter, next->first.serializeText());
                Native::push(iter, &next->second);
                ++next;
                return 2;
            }>(state, 1);
            return 1;
        }>(lua, "__pairs");
        lua_pop(lua, 1);
    }

    void addJournalClassTopicBindings(lua_State* lua, const MWBase::Journal* journal)
    {
        Native::Properties<const MWDialogue::Topic*> topicBindingsClass(lua);
        topicBindingsClass.setMeta("__tostring", [](const MWDialogue::Topic* topic) {
            return "MWDialogue_Journal_Topic: \"" + std::string{ topic->getName() } + "\"";
        });
        topicBindingsClass.add("id", [](const MWDialogue::Topic* topic) { return topic->getTopic().serializeText(); });
        topicBindingsClass.add("name", [](const MWDialogue::Topic* topic) { return topic->getName(); });
        topicBindingsClass.add(
            "entries", [](const MWDialogue::Topic* topic) { return MWLua::TopicEntries{ topic->getTopic() }; });
        topicBindingsClass.finish();
    }

    void addJournalClassTopicEntriesListBindings(lua_State* lua, const MWBase::Journal* journal)
    {
        beginListBinding<TopicEntries>(lua);
        Native::bind(lua, "__tostring", [journal](const MWLua::TopicEntries& topicEntries) {
            const MWDialogue::Topic& topic = getTopicDataOrThrow(topicEntries.mTopicId, journal);
            return "MWDialogue_Journal_Topic_WrittenEntries for \"" + std::string{ topic.getName() }
            + "\": " + std::to_string(topic.size()) + " elements";
        });
        Native::bind(lua, "__len", [journal](const MWLua::TopicEntries& topicEntries) {
            const MWDialogue::Topic& topic = getTopicDataOrThrow(topicEntries.mTopicId, journal);
            return topic.size();
        });
        Native::bind(lua, "__index",
            [journal](const MWLua::TopicEntries& topicEntries, size_t index) -> const MWDialogue::Entry* {
                const MWDialogue::Topic& topic = getTopicDataOrThrow(topicEntries.mTopicId, journal);

                if (index == 0 || index > topic.size())
                    return nullptr;
                index = LuaUtil::fromLuaIndex(index);
                return &topic[index];
            });
        setArrayIteration(lua);
        lua_pop(lua, 1);
    }

    void addJournalClassTopicEntryBindings(lua_State* lua, const MWBase::Journal* journal)
    {
        Native::Properties<const MWDialogue::Entry*> topicEntryBindingsClass(lua);
        topicEntryBindingsClass.setMeta("__tostring", [](const MWDialogue::Entry* topicEntry) {
            return "MWDialogue_Journal_Topic_WrittenEntry: " + topicEntry->mInfoId.toDebugString();
        });
        topicEntryBindingsClass.add(
            "id", [](const MWDialogue::Entry* topicEntry) { return topicEntry->mInfoId.serializeText(); });
        topicEntryBindingsClass.add(
            "text", [](const MWDialogue::Entry* topicEntry) -> std::string_view { return topicEntry->mText; });
        topicEntryBindingsClass.add(
            "actor", [](const MWDialogue::Entry* topicEntry) -> std::string_view { return topicEntry->mActorName; });
        topicEntryBindingsClass.finish();
    }

    void addJournalClassJournalEntriesListBindings(lua_State* lua, const MWBase::Journal* journal)
    {
        beginListBinding<JournalEntries>(lua);
        Native::bind(lua, "__tostring", [journal](const MWLua::JournalEntries&) {
            const size_t numberOfEntries = journal->getEntries().size();
            return "{MWDialogue_Journal_WrittenEntries: " + std::to_string(numberOfEntries) + " journal text entries}";
        });
        Native::bind(lua, "__len", [journal](const MWLua::JournalEntries&) { return journal->getEntries().size(); });
        Native::bind(lua, "__index",
            [journal](const MWLua::JournalEntries&, size_t index) -> const MWDialogue::StampedJournalEntry* {
                if (index == 0 || index > journal->getEntries().size())
                    return nullptr;
                index = LuaUtil::fromLuaIndex(index);
                return &journal->getEntries()[index];
            });
        setArrayIteration(lua);
        lua_pop(lua, 1);
    }

    void addJournalClassJournalEntryBindings(lua_State* lua, const MWBase::Journal* journal)
    {
        Native::Properties<const MWDialogue::StampedJournalEntry*> journalEntryBindingsClass(lua);
        journalEntryBindingsClass.setMeta("__tostring", [](const MWDialogue::StampedJournalEntry* journalEntry) {
            return "MWDialogue_Journal_WrittenEntry: " + journalEntry->mTopic.toDebugString();
        });
        journalEntryBindingsClass.add("id",
            [](const MWDialogue::StampedJournalEntry* journalEntry) { return journalEntry->mInfoId.serializeText(); });
        journalEntryBindingsClass.add(
            "text", [](const MWDialogue::StampedJournalEntry* journalEntry) -> std::string_view {
                return journalEntry->mText;
            });
        journalEntryBindingsClass.add("questId",
            [](const MWDialogue::StampedJournalEntry* journalEntry) { return journalEntry->mTopic.serializeText(); });
        journalEntryBindingsClass.add(
            "day", [](const MWDialogue::StampedJournalEntry* journalEntry) { return journalEntry->mDay; });
        journalEntryBindingsClass.add(
            "month", [](const MWDialogue::StampedJournalEntry* journalEntry) { return journalEntry->mMonth + 1; });
        journalEntryBindingsClass.add("dayOfMonth",
            [](const MWDialogue::StampedJournalEntry* journalEntry) { return journalEntry->mDayOfMonth; });
        journalEntryBindingsClass.finish();
    }

    void addPlayerBindings(lua_State* lua, const Context& context)
    {
        using namespace LuaUtil::Binding;
        MWBase::Journal* const journal = MWBase::Environment::get().getJournal();

        Native::bind(lua, "journal", [journal](const Object& object) -> const MWBase::Journal* {
            verifyPlayer(object);
            return journal;
        });
        addJournalClassBindings(lua, journal);
        addJournalClassTopicsListBindings(lua, journal);
        addJournalClassTopicBindings(lua, journal);
        addJournalClassTopicEntriesListBindings(lua, journal);
        addJournalClassTopicEntryBindings(lua, journal);
        addJournalClassJournalEntriesListBindings(lua, journal);
        addJournalClassJournalEntryBindings(lua, journal);

        Native::bind(lua, "quests", [](const Object& object) {
            verifyPlayer(object);
            return Quests{ .mMutable = object.isGObject() || object.isSelfObject() };
        });
        beginListBinding<Quests>(lua);
        Native::bind(lua, "__tostring", [](const Quests&) { return "Quests"; });
        Native::bind(lua, "__index", [](const Quests& self, std::string_view questId) -> std::optional<Quest> {
            const auto quest = ESM::RefId::deserializeText(questId);
            const auto* dial = MWBase::Environment::get().getESMStore()->get<ESM::Dialogue>().search(quest);
            if (!dial || dial->mType != ESM::Dialogue::Journal)
                return std::nullopt;
            return Quest{ .mQuestId = quest, .mMutable = self.mMutable };
        });
        setFunction<+[](lua_State* state) -> int {
            const auto& self = Native::read<Quests>(state, 1);
            const auto& quests = MWBase::Environment::get().getJournal()->getQuests();
            lua_createtable(state, static_cast<int>(quests.size()), 0);
            int index = 1;
            for (const auto& [id, _] : quests)
            {
                Native::pushUsertype(state, Quest{ id, self.mMutable });
                lua_rawseti(state, -2, index++);
            }
            lua_pushinteger(state, 0);
            pushFunction<+[](lua_State* iter) -> int {
                const auto next = lua_tointeger(iter, lua_upvalueindex(2)) + 1;
                lua_rawgeti(iter, lua_upvalueindex(1), static_cast<int>(next));
                if (lua_isnil(iter, -1))
                    return 0;
                const auto& value = Native::read<Quest>(iter, -1);
                lua_pushinteger(iter, next);
                lua_replace(iter, lua_upvalueindex(2));
                pushString(iter, value.mQuestId.serializeText());
                lua_insert(iter, -2);
                return 2;
            }>(state, 2);
            return 1;
        }>(lua, "__pairs");
        lua_pop(lua, 1);

        Native::Properties<Quest> quest(lua);
        quest.setMeta("__tostring", [](const Quest& self) { return "Quest[" + self.mQuestId.serializeText() + "]"; });

        auto getQuestStage = [journal](const Quest& self) -> int {
            const MWDialogue::Quest* questPtr = journal->getQuestOrNull(self.mQuestId);
            if (questPtr == nullptr)
                return 0;
            return journal->getJournalIndex(self.mQuestId);
        };
        auto setQuestStage = [context](const Quest& self, int stage) {
            if (!self.mMutable)
                throw std::runtime_error("Value can only be changed in global or player scripts!");
            context.mLuaManager->addAction(
                [self, stage] { MWBase::Environment::get().getJournal()->setJournalIndex(self.mQuestId, stage); },
                "setQuestStageAction");
        };
        quest.add("stage", getQuestStage, setQuestStage);

        quest.add("id", [](const Quest& q) -> std::string { return q.mQuestId.serializeText(); });
        quest.add("started", [journal](const Quest& q) { return journal->getQuestOrNull(q.mQuestId) != nullptr; });
        quest.add(
            "finished",
            [journal](const Quest& q) -> bool {
                const MWDialogue::Quest* questPtr = journal->getQuestOrNull(q.mQuestId);
                if (questPtr == nullptr)
                    return false;
                return questPtr->isFinished();
            },
            [journal, context](const Quest& q, bool finished) {
                if (!q.mMutable)
                    throw std::runtime_error("Value can only be changed in global or player scripts!");
                context.mLuaManager->addAction(
                    [q, finished, journal] { journal->getOrStartQuest(q.mQuestId).setFinished(finished); },
                    "setQuestFinishedAction");
            });
        quest.method("addJournalEntry", [context](const Quest& q, int stage, std::optional<GObject> actor) {
            if (!q.mMutable)
                throw std::runtime_error("Can only be used in global or player scripts!");
            // The journal mwscript function has a try function here, we will make the lua function throw an
            // error. However, the addAction will cause it to error outside of this function.
            context.mLuaManager->addAction(
                [actor = std::move(actor), q, stage] {
                    MWWorld::Ptr actorPtr;
                    if (actor)
                        actorPtr = actor->ptr();
                    MWBase::Environment::get().getJournal()->addEntry(q.mQuestId, stage, actorPtr);
                },
                "addJournalEntryAction");
        });
        quest.finish();

        lua_newtable(lua);
        lua_pushliteral(lua, "playercontrols");
        lua_setfield(lua, -2, "Controls");
        lua_pushliteral(lua, "playerfighting");
        lua_setfield(lua, -2, "Fighting");
        lua_pushliteral(lua, "playerjumping");
        lua_setfield(lua, -2, "Jumping");
        lua_pushliteral(lua, "playerlooking");
        lua_setfield(lua, -2, "Looking");
        lua_pushliteral(lua, "playermagic");
        lua_setfield(lua, -2, "Magic");
        lua_pushliteral(lua, "playerviewswitch");
        lua_setfield(lua, -2, "ViewMode");
        lua_pushliteral(lua, "vanitymode");
        lua_setfield(lua, -2, "VanityMode");
        LuaUtil::wrapReadOnly(lua, true);
        lua_setfield(lua, -2, "CONTROL_SWITCH");

        MWBase::InputManager* input = MWBase::Environment::get().getInputManager();
        Native::bind(lua, "getControlSwitch", [input](const Object& object, std::string_view key) {
            verifyPlayer(object);
            // Legacy controls poll these switches even when no native window mode is on the stack.
            if ((key == "playercontrols" || key == "playerlooking" || key == "playerviewswitch")
                && MWBase::Environment::get().getWindowManager()->isUiInputCaptured())
                return false;
            return input->getControlSwitch(key);
        });
        Native::bind(lua, "setControlSwitch", [input](const Object& object, std::string_view key, bool v) {
            verifyPlayer(object);
            if (object.isLObject() && !object.isSelfObject())
                throw std::runtime_error("Only player and global scripts can toggle control switches.");
            input->toggleControlSwitch(key, v);
        });
        Native::bind(lua, "isTeleportingEnabled", [](const Object& object) -> bool {
            verifyPlayer(object);
            return MWBase::Environment::get().getWorld()->isTeleportingEnabled();
        });
        Native::bind(lua, "setTeleportingEnabled", [](const Object& object, bool state) {
            verifyPlayer(object);
            if (object.isLObject() && !object.isSelfObject())
                throw std::runtime_error("Only player and global scripts can toggle teleportation.");
            MWBase::Environment::get().getWorld()->enableTeleporting(state);
        });
        Native::bind(lua, "addTopic", [](const Object& object, std::string_view topicId) {
            verifyPlayer(object);

            ESM::RefId topic = ESM::RefId::deserializeText(topicId);
            const ESM::Dialogue* dialogueRecord
                = MWBase::Environment::get().getESMStore()->get<ESM::Dialogue>().search(topic);

            if (!dialogueRecord)
                throw std::runtime_error(
                    "Failed to add topic \"" + std::string(topicId) + "\": topic record not found");

            if (dialogueRecord->mType != ESM::Dialogue::Topic)
                throw std::runtime_error("Failed to add topic \"" + std::string(topicId) + "\": record is not a topic");

            MWBase::Environment::get().getDialogueManager()->addTopic(topic);
        });
        Native::bind(
            lua, "sendMenuEvent", [context](const Object& object, std::string eventName, Native::Value eventData) {
                verifyPlayer(object);
                if (lua_isnone(eventData.lua, eventData.index))
                    lua_pushnil(eventData.lua);
                context.mLuaEvents->addMenuEvent(
                    { std::move(eventName), LuaUtil::serialize(eventData.lua, eventData.index) });
            });

        Native::bind(lua, "getCrimeLevel", [](const Object& o) -> int {
            const MWWorld::Class& cls = o.ptr().getClass();
            return cls.getNpcStats(o.ptr()).getBounty();
        });
        Native::bind(lua, "setCrimeLevel", [](const Object& o, int amount) {
            verifyPlayer(o);
            if (!o.isGObject())
                throw std::runtime_error("Only global scripts can change crime level");
            const MWWorld::Class& cls = o.ptr().getClass();
            cls.getNpcStats(o.ptr()).setBounty(amount);
            if (amount == 0)
                MWBase::Environment::get().getWorld()->getPlayer().recordCrimeId();
        });
        Native::bind(lua, "isCharGenFinished", [](const Object&) -> bool {
            return MWBase::Environment::get().getWorld()->getGlobalFloat(MWWorld::Globals::sCharGenState) == -1;
        });

        Native::constants(lua, "OFFENSE_TYPE",
            { { "Theft", static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_Theft) },
                { "Assault", static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_Assault) },
                { "Murder", static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_Murder) },
                { "Trespassing", static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_Trespassing) },
                { "SleepingInOwnedBed",
                    static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_SleepingInOwnedBed) },
                { "Pickpocket", static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_Pickpocket) } });
        Native::bind(lua, "_runStandardCommitCrime",
            [](const Object& o, const std::optional<Object> victim, int type, std::string_view faction,
                std::optional<int> arg, std::optional<bool> victimAware) {
                verifyPlayer(o);
                if (victim.has_value() && !victim->ptrOrEmpty().isEmpty())
                    verifyNpc(victim->ptrOrEmpty().getClass());
                if (!o.isGObject())
                    throw std::runtime_error("Only global scripts can commit crime");
                if (type < 0 || type > MWBase::MechanicsManager::OffenseType::OT_Pickpocket)
                    throw std::runtime_error("Invalid offense type");

                ESM::RefId factionId = parseFactionId(faction);
                // If the faction is provided but not found, error out
                if (faction != "" && factionId == ESM::RefId())
                    throw std::runtime_error("Faction does not exist");

                MWWorld::Ptr victimObj = nullptr;
                if (victim.has_value())
                    victimObj = victim->ptrOrEmpty();
                return MWBase::Environment::get().getMechanicsManager()->commitCrime(o.ptr(), victimObj,
                    static_cast<MWBase::MechanicsManager::OffenseType>(type), factionId, arg.value_or(0),
                    victimAware.value_or(false));
            });

        pushBirthSignRecordBindings(lua);
        lua_setfield(lua, -2, "birthSigns");
        Native::bind(lua, "getBirthSign", [](const Object& object) -> std::string {
            verifyPlayer(object);
            return MWBase::Environment::get().getWorld()->getPlayer().getBirthSign().serializeText();
        });
        Native::bind(lua, "setBirthSign", [](const Object& object, Native::Value recordOrId) {
            verifyPlayer(object);
            if (!object.isGObject())
                throw std::runtime_error("Only global scripts can change birth signs");
            MWBase::Environment::get().getWorld()->getPlayer().setBirthSign(toBirthSignId(recordOrId));
        });
    }
}
