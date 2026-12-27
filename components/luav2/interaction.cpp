#include "interaction.hpp"

#include "call.hpp"
#include "combat.hpp"
#include "commerce.hpp"
#include "inventory.hpp"
#include "morrowindrecords.hpp"
#include "recordservice.hpp"
#include "worldbindings.hpp"

#include <cmath>
#include <components/misc/strings/algorithm.hpp>
#include <components/debug/debuglog.hpp>
#include <luav2/activationrules.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int getCurrent(lua_State* lua);
        bool canInteract(WorldBindings& view, const ObjectPtr& actor, const ObjectPtr& target);
        bool evaluateInteractionRule(WorldBindings& view, const ObjectPtr& player, const ObjectPtr& target,
            std::string_view action);
        int getSpeech(lua_State* lua);
        int finishSpeech(lua_State* lua);
        int choose(lua_State* lua);
        void pushDialogueEngine(lua_State* lua, WorldBindings& view);
        World::VoiceLine selectVoice(WorldBindings& view, const ObjectPtr& speaker, const ObjectPtr& actor,
            std::string_view topic, int roll);
        std::optional<Interaction> runInteraction(
            WorldBindings& view, const ObjectPtr& actor, const ObjectPtr& target, InteractionInput choice);
    }

    void registerInteractionService(Runtime& runtime, WorldBindings& view)
    {
        runtime.registerService(Role::Client, "InteractionService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, &view);
            setFunction<getCurrent>(lua, "GetCurrent", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<choose>(lua, "Choose", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getSpeech>(lua, "GetSpeech", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<finishSpeech>(lua, "FinishSpeech", 1);
        });

        runtime.registerService(Role::Server, "InteractionService", [&](lua_State* lua) {
            const int service = lua_gettop(lua);
            view.mInteractionEnded.push(lua);
            lua_setfield(lua, service, "InteractionEnded");
            loadText(lua, sTes3Dialogue, "morrowind/dialogue.lua");
            pushDialogueEngine(lua, view);
            view.mDialogueEngine = RegistryRef(lua, -1);
            pushCommerce(lua, view);
            view.mCrime.push(lua);
            loadText(lua, sTes3Keywords, "morrowind/keywords.lua");
            call(lua, 0, 1);
            loadText(lua, sTes3Persuasion, "morrowind/dialogue/persuasion.lua");
            view.mInventoryService.push(lua);
            view.mCrime.push(lua);
            constexpr const RecordType* records[]{ &MorrowindRecords::Skill };
            RecordService::pushCollections(lua, view, records);
            call(lua, 3, 1);
            lua_pushvalue(lua, service);
            call(lua, 6, 7);
            view.mCanInteract = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            view.world().mCanInteract = [&view](const ObjectPtr& actor, const ObjectPtr& target) {
                return canInteract(view, actor, target);
            };
            view.mSelectVoice = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            view.world().mVoice = [&view](const auto& speaker, const auto& actor, auto topic, int roll) {
                return selectVoice(view, speaker, actor, topic, roll);
            };
            view.mInteractionRule = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            lua_setfield(lua, service, "RegisterActivationRule");
            view.world().mInteractionRule = [&view](const ObjectPtr& player, const ObjectPtr& target, std::string_view action) {
                return evaluateInteractionRule(view, player, target, action);
            };
            view.mRegisterDialogue = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            view.mInteract = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            lua_setfield(lua, service, "RegisterHandler");
            view.world().mInteract = [&view](const ObjectPtr& actor, const ObjectPtr& target, InteractionInput choice) {
                return runInteraction(view, actor, target, choice);
            };
        });
    }

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        int pushPage(lua_State* lua, WorldBindings& view, const ObjectPtr& player)
        {
            if (!player || !player->mState.mInteraction)
            {
                lua_pushnil(lua);
                return 1;
            }
            const auto& page = *player->mState.mInteraction;
            lua_newtable(lua);
            view.push(lua, view.world().find(page.mTarget));
            lua_setfield(lua, -2, "Target");
            if (page.mTarget.starts_with("mwscript:"))
            {
                pushString(lua, page.mTarget.substr(9));
                lua_setfield(lua, -2, "Prompt");
            }
            if (!page.mSpeaker.empty())
            {
                const auto speaker = view.world().find(page.mSpeaker);
                if (speaker && isA(speaker->mState.mKind, "Actor"))
                    view.push(lua, speaker);
                else
                    lua_pushnil(lua);
                lua_setfield(lua, -2, "Speaker");
            }
            lua_pushboolean(lua, page.canClose());
            lua_setfield(lua, -2, "CanClose");
            lua_newtable(lua);
            for (const auto& [key, value] : page.mData)
            {
                if (const auto* text = std::get_if<std::string>(&value))
                    pushString(lua, *text);
                else if (const auto* number = std::get_if<double>(&value))
                    lua_pushnumber(lua, *number);
                else
                    lua_pushboolean(lua, std::get<bool>(value));
                lua_setfield(lua, -2, key.c_str());
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "Data");
            lua_newtable(lua);
            for (const auto& [id, item] : page.mItems)
            {
                lua_pushinteger(lua, item.mValue);
                lua_setfield(lua, -2, id.c_str());
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "Items");
            pushString(lua, page.mText);
            lua_setfield(lua, -2, "Text");
            lua_pushnumber(lua, page.mRevision);
            lua_setfield(lua, -2, "Revision");
            lua_newtable(lua);
            int index = 0;
            for (const auto& option : page.mOptions)
            {
                pushString(lua, option);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "Options");
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int pushSpeech(lua_State* lua, WorldBindings& view, const ObjectPtr& player)
        {
            if (!player || !player->mState.mSpeech)
            {
                lua_pushnil(lua);
                return 1;
            }
            const auto& line = *player->mState.mSpeech;
            lua_newtable(lua);
            const auto speaker = view.world().find(line.mSpeaker);
            if (speaker && isA(speaker->mState.mKind, "Actor"))
            {
                view.push(lua, speaker);
                lua_setfield(lua, -2, "Speaker");
            }
            pushString(lua, line.mFile);
            lua_setfield(lua, -2, "File");
            pushString(lua, line.mText);
            lua_setfield(lua, -2, "Text");
            lua_pushnumber(lua, line.mRevision);
            lua_setfield(lua, -2, "Revision");
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int getCurrent(lua_State* lua)
        {
            auto& view = bindings(lua);
            return pushPage(lua, view, view.world().find(view.mLocalPlayer));
        }

        int getSpeech(lua_State* lua)
        {
            auto& view = bindings(lua);
            return pushSpeech(lua, view, view.world().find(view.mLocalPlayer));
        }

        bool canInteract(WorldBindings& view, const ObjectPtr& actor, const ObjectPtr& target)
        {
            WorldEvaluation guard(view.world());
            bool allowed = false;
            try
            {
                runProtected(view.mCanInteract.state(), [&](lua_State* lua) {
                    view.mCanInteract.push(lua);
                    view.push(lua, actor);
                    view.push(lua, target);
                    call(lua, 2, 1);
                    allowed = checkBoolean(lua, -1);
                });
            }
            catch (const std::exception& error)
            {
                Log(Debug::Error) << "Interaction permission check failed: " << error.what();
            }
            return allowed;
        }

        bool evaluateInteractionRule(WorldBindings& view, const ObjectPtr& player, const ObjectPtr& target,
            std::string_view action)
        {
            WorldEvaluation guard(view.world());
            bool allowed = false;
            try
            {
                runProtected(view.mInteractionRule.state(), [&](lua_State* lua) {
                    view.mInteractionRule.push(lua);
                    view.push(lua, player);
                    view.push(lua, target);
                    pushString(lua, action);
                    pushPage(lua, view, player);
                    pushSpeech(lua, view, player);
                    call(lua, 5, 1);
                    allowed = checkBoolean(lua, -1);
                });
            }
            catch (const std::exception& error)
            {
                Log(Debug::Error) << "Interaction rule rejected activation: " << error.what();
            }
            return allowed;
        }

        int finishSpeech(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto player = view.world().find(view.mLocalPlayer);
            const double revision = checkNumber(lua, 2);
            if (player && player->mState.mSpeech && player->mState.mSpeech->mRevision == revision)
                view.world().mFinishedSpeech = player->mState.mSpeech->mRevision;
            return 0;
        }

        int choose(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto player = world.find(view.mLocalPlayer);
            const double revision = checkNumber(lua, 2);
            const double index = checkNumber(lua, 3);
            const auto* page = player && player->mState.mInteraction ? &*player->mState.mInteraction : nullptr;
            const bool valid = !world.mChoice && page && page->mRevision == revision && index >= 0
                && index <= page->mOptions.size() && std::floor(index) == index && (index != 0 || page->canClose());
            if (valid)
            {
                InteractionChoice choice{ page->mRevision, static_cast<std::uint8_t>(index) };
                if (lua_istable(lua, 4))
                {
                    const int count = lua_objlen(lua, 4);
                    if (count > static_cast<int>(InteractionChoice::MaxFields))
                        throw std::invalid_argument("Too many interaction fields");
                    for (int i = 1; i <= count; ++i)
                    {
                        lua_rawgeti(lua, 4, i);
                        const auto field = checkString(lua, -1);
                        if (field.size() > InteractionChoice::MaxFieldBytes)
                            throw std::invalid_argument("Interaction field exceeds 512 bytes");
                        choice.mFields.emplace_back(field);
                        lua_pop(lua, 1);
                    }
                }
                else if (!lua_isnoneornil(lua, 4))
                {
                    choice.mText = checkString(lua, 4);
                    if (choice.mText.size() > 64)
                        throw std::invalid_argument("Interaction response exceeds 64 bytes");
                }
                world.mChoice = std::move(choice);
            }
            lua_pushboolean(lua, valid);
            return 1;
        }

        int spellbook(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto actor = checkObject(lua, 1, view);
            const auto& world = view.world();
            lua_newtable(lua);
            if (world.mInventorySystem)
            {
                int index = 0;
                const auto bag = world.find("inventory:" + actor->mState.mId);
                for (const auto& id : world.mInventorySystem->spellbook(bag))
                {
                    pushString(lua, id);
                    lua_rawseti(lua, -2, ++index);
                }
            }
            return 1;
        }

        void pushDialogueEngine(lua_State* lua, WorldBindings& view)
        {
            loadText(lua, sTes3DialogueEngine, "morrowind/dialogue/engine.lua");
            lua_getfield(lua, LUA_REGISTRYINDEX, "Numidium.Tes3Dialogue");
            lua_pushnil(lua);
            lua_setfield(lua, LUA_REGISTRYINDEX, "Numidium.Tes3Dialogue");

            loadText(lua, sTes3DialogueConditions, "morrowind/dialogue/conditions.lua");
            lua_newtable(lua);
            const int operations = lua_gettop(lua);
            pushActorOperations(lua, view);
            lua_pushlightuserdata(lua, &view);
            setFunction<spellbook>(lua, "Spellbook", 1);
            const auto& settings = view.world().mGameSettings;
            if (const auto it = settings.find("sdefaultcellname"); it != settings.end())
            {
                pushString(lua, std::get<std::string>(it->second));
                lua_setfield(lua, -2, "Wilderness");
            }
            view.mCrime.push(lua);
            const int crime = lua_gettop(lua);
            constexpr const RecordType* records[]{ &MorrowindRecords::Cell, &MorrowindRecords::Region,
                &MorrowindRecords::Faction, &MorrowindRecords::Spell, &MorrowindRecords::DialogueInfo };
            RecordService::pushCollections(lua, view, records);
            const int collections = lua_gettop(lua);
            loadText(lua, sTes3CellNames, "morrowind/cell_names.lua");
            call(lua, 0, 1);
            loadText(lua, sTes3DialogueState, "morrowind/dialogue/state.lua");
            lua_pushvalue(lua, operations);
            lua_pushvalue(lua, collections);
            call(lua, 2, 1);
            const int state = lua_gettop(lua);
            loadText(lua, sTes3Disposition, "morrowind/disposition.lua");
            lua_pushvalue(lua, operations);
            lua_pushvalue(lua, collections);
            lua_pushvalue(lua, state);
            call(lua, 3, 1);
            lua_setfield(lua, crime, "Disposition");
            call(lua, 5, 1);
            loadText(lua, sTes3Journal, "morrowind/dialogue/journal.lua");
            view.mPersistenceService.push(lua);
            view.mReplicationService.push(lua);
            lua_pushvalue(lua, -4); // Conditions
            loadText(lua, sPrivatePages, "private_pages.lua");
            call(lua, 0, 1);
            loadText(lua, sDialogueSignal, "signal.lua");
            call(lua, 0, 1);
            call(lua, 5, 1);
            call(lua, 3, 1);
        }

        World::VoiceLine selectVoice(WorldBindings& view, const ObjectPtr& speaker, const ObjectPtr& actor,
            std::string_view topic, int roll)
        {
            World::VoiceLine line;
            if (!speaker || !actor)
                return line;
            runProtected(view.mSelectVoice.state(), [&](lua_State* lua) {
                view.mSelectVoice.push(lua);
                view.push(lua, speaker);
                view.push(lua, actor);
                pushString(lua, topic);
                lua_pushinteger(lua, roll);
                call(lua, 4, 2);
                if (!lua_isnil(lua, -2))
                {
                    line.mPath = checkString(lua, -2);
                    line.mSubtitle = checkString(lua, -1);
                }
            });
            return line;
        }

        // Keep page metadata within the same limits as the private interaction packet.
        void readPageData(lua_State* lua, Interaction& page, WorldBindings& view)
        {
            auto& fields = page.mData;
            lua_pushnil(lua);
            while (lua_next(lua, -2))
            {
                if (lua_type(lua, -2) != LUA_TSTRING)
                    throw std::runtime_error("Expected an interaction field name");
                const std::string key(checkString(lua, -2));
                if (fields.size() >= 96 || key.empty() || key.size() > 128 || key.find('\0') != std::string::npos)
                    throw std::runtime_error("Invalid interaction field");
                if (key == "Anchor" && lua_isuserdata(lua, -1))
                    page.mTarget = checkObject(lua, -1, view)->mState.mId;
                else if (key == "Items" && lua_istable(lua, -1))
                {
                    lua_pushnil(lua);
                    while (lua_next(lua, -2))
                    {
                        const auto item = checkObject(lua, -2, view);
                        const auto value = checkNumber(lua, -1);
                        if (!item->mState.mStack || page.mItems.size() >= Interaction::MaxItems
                            || !(value >= INT32_MIN && value <= INT32_MAX && std::floor(value) == value))
                            throw std::runtime_error("Invalid interaction item");
                        page.mItems.emplace(item->mState.mId,
                            Interaction::Item{ item->mState.mParent, static_cast<std::int32_t>(value) });
                        lua_pop(lua, 1);
                    }
                }
                else if (lua_isboolean(lua, -1))
                    fields[key] = bool(lua_toboolean(lua, -1));
                else if (lua_type(lua, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(lua, -1)))
                    fields[key] = lua_tonumber(lua, -1);
                else if (lua_type(lua, -1) == LUA_TSTRING && lua_objlen(lua, -1) <= 512)
                    fields[key] = std::string(checkString(lua, -1));
                else
                    throw std::runtime_error("Invalid interaction value");
                lua_pop(lua, 1);
            }
        }

        std::optional<Interaction> runInteraction(
            WorldBindings& view, const ObjectPtr& actor, const ObjectPtr& target, InteractionInput choice)
        {
            std::optional<Interaction> result;
            try
            {
                runProtected(view.mInteract.state(), [&](lua_State* lua) {
                    view.mInteract.push(lua);
                    view.push(lua, actor);
                    view.push(lua, target);
                    lua_pushinteger(lua, choice.mIndex);
                    pushString(lua, choice.mText);
                    lua_createtable(lua, static_cast<int>(choice.mFields.size()), 0);
                    int index = 0;
                    for (const auto& field : choice.mFields)
                    {
                        pushString(lua, field);
                        lua_rawseti(lua, -2, ++index);
                    }
                    call(lua, 5, 3);
                    if (lua_isnil(lua, -3))
                        return;
                    auto& page = result.emplace();
                    if (lua_istable(lua, -1))
                        readPageData(lua, page, view);
                    lua_pop(lua, 1);
                    page.mText = checkString(lua, -2);
                    if (page.mText.size() > 2048 || !lua_istable(lua, -1) || lua_objlen(lua, -1) > 64)
                        throw std::runtime_error("Invalid interaction page");
                    const int count = lua_objlen(lua, -1);
                    for (int i = 1; i <= count; ++i)
                    {
                        lua_rawgeti(lua, -1, i);
                        if (page.mOptions.emplace_back(checkString(lua, -1)).size() > 256)
                            throw std::runtime_error("Interaction option too long");
                        lua_pop(lua, 1);
                    }
                });
                return result;
            }
            catch (const std::exception& error)
            {
                Log(Debug::Error) << "SERVER interaction failed: " << error.what();
                return {};
            }
        }
    }
}
