#include "context.hpp"

#include <components/debug/debuglog.hpp>
#include <components/luav2/simulationservices.hpp>
#include <components/luav2/datatypes/math.hpp>
#include <components/luav2/combat.hpp>
#include <components/luav2/inventory.hpp>
#include <components/luav2/morrowindrecords.hpp>
#include <components/luav2/recordservice.hpp>
#include <mwscript/rules.hpp>

#include <numbers>

namespace MWScriptServer
{
    using namespace LuaUtil::Binding;

    namespace
    {
        Runtime& runtime(lua_State* lua)
        {
            return *static_cast<Runtime*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        Invocation& current(lua_State* lua)
        {
            auto& engine = runtime(lua);
            if (!engine.mActive || lua_tonumber(lua, lua_upvalueindex(2)) != engine.mGeneration)
                throw std::runtime_error("Expired MWScript invocation");
            return *engine.mActive;
        }

        template<bool Function>
        int registerHandler(lua_State* lua)
        {
            auto& engine = runtime(lua);
            const auto name = lower(checkString(lua, 2));
            if (!engine.mReturns.contains(name) || (engine.mReturns.at(name) != ' ') != Function || !lua_isfunction(lua, 3))
                throw std::runtime_error("Invalid MWScript handler for " + name);
            engine.mHandlers.insert_or_assign(engine.mAliases.at(name), RegistryRef(lua, 3));
            return 0;
        }

        int setPlayerGlobal(lua_State* lua)
        {
            auto& engine = runtime(lua);
            const auto actor = LuaV2::checkObject(lua, 2, engine.mView);
            const auto player = engine.mWorld.find("player:" + std::to_string(actor->mState.mNetworkId));
            const auto key = lower(checkString(lua, 3));
            const double value = checkNumber(lua, 4);
            if (!player || player->mState.mActor != actor->mState.mId || !std::isfinite(value)
                || !engine.mGlobalScopes.contains(key) || engine.mGlobalScopes.at(key) != "Character")
                throw std::runtime_error("Expected a player actor and a character-scoped global");
            if (engine.mCatalog.mGlobals.contains(key) && engine.mWorld.mReadGlobal(player, key) != value)
            {
                engine.storage(player, key, true)["var/" + key] = value;
                engine.globalChanged(key);
            }
            return 0;
        }

        template<bool Execute>
        int dialogueText(lua_State* lua)
        {
            auto& engine = runtime(lua);
            const auto actor = LuaV2::checkObject(lua, 1, engine.mView);
            const auto speaker = LuaV2::checkObject(lua, 2, engine.mView);
            const auto player = engine.mWorld.find("player:" + std::to_string(actor->mState.mNetworkId));
            if (!player || player->mState.mActor != actor->mState.mId)
                return 0;

            const std::string text(checkString(lua, 3));
            if constexpr (Execute)
                lua_pushboolean(lua, engine.result(player, speaker, text));
            else
                pushString(lua, engine.formatDialogue(player, speaker, text));
            return 1;
        }

        int dialogueGlobal(lua_State* lua)
        {
            auto& engine = runtime(lua);
            const auto actor = LuaV2::checkObject(lua, 1, engine.mView);
            const auto player = engine.mWorld.find("player:" + std::to_string(actor->mState.mNetworkId));
            const auto key = lower(checkString(lua, 2));
            if (!player || !engine.mCatalog.mGlobals.contains(key))
                return 0;
            lua_pushnumber(lua, engine.mWorld.mReadGlobal(player, key));
            return 1;
        }

        template<bool Write>
        int accessObjectLocal(lua_State* lua)
        {
            auto& engine = runtime(lua);
            const auto actor = LuaV2::checkObject(lua, 2, engine.mView);
            const auto owner = LuaV2::checkObject(lua, 3, engine.mView);
            const auto player = engine.mWorld.find("player:" + std::to_string(actor->mState.mNetworkId));
            const auto name = lower(checkString(lua, 4));
            std::optional<double> result;
            if (player && player->mState.mActor == actor->mState.mId)
            {
                std::optional<double> value;
                if constexpr (Write)
                    value = checkNumber(lua, 5);
                result = engine.objectLocal(player, owner, name, value);
            }
            if constexpr (Write)
                lua_pushboolean(lua, result.has_value());
            else if (result)
                lua_pushnumber(lua, *result);
            else
                lua_pushnil(lua);
            return 1;
        }

        template<bool Global>
        int setScope(lua_State* lua)
        {
            auto& engine = runtime(lua);
            const auto name = lower(checkString(lua, 2));
            const auto scope = checkString(lua, 3);
            if (scope != "World" && scope != "Session" && scope != "Character" && (Global || (scope != "Object" && scope != "CharacterObject")))
                throw std::runtime_error("Invalid MWScript scope");
            (Global ? engine.mGlobalScopes : engine.mScriptScopes)[name] = scope;
            return 0;
        }

        template<auto Handler>
        void bindService(lua_State* lua, Runtime& engine, const char* name)
        {
            lua_pushlightuserdata(lua, &engine);
            setFunction<Handler>(lua, name, 1);
        }

        template<auto Handler>
        void bindContext(lua_State* lua, Runtime& engine, const char* name)
        {
            lua_pushlightuserdata(lua, &engine);
            lua_pushnumber(lua, static_cast<double>(engine.mGeneration));
            setFunction<Handler>(lua, name, 2);
        }

        int resolve(lua_State* lua);
        int resolveReference(lua_State* lua);
        int getGlobal(lua_State* lua);
        int getLocal(lua_State* lua);
        int setLocal(lua_State* lua);
        int setGlobal(lua_State* lua);
        int isRunning(lua_State* lua);
        int setRunning(lua_State* lua);
        int travel(lua_State* lua);
        int prompt(lua_State* lua);
        int button(lua_State* lua);
        int activate(lua_State* lua);
        int setProfile(lua_State* lua);
        int itemCount(lua_State* lua);
        int setDisabled(lua_State* lua);
        int hasSpell(lua_State* lua);
        int changeItems(lua_State* lua);
    }

    void Runtime::registerService(lua_State* lua)
    {
        bindService<registerHandler<false>>(lua, *this, "RegisterCommand");
        bindService<registerHandler<true>>(lua, *this, "RegisterFunction");
        bindService<setScope<false>>(lua, *this, "SetScriptScope");
        bindService<accessObjectLocal<false>>(lua, *this, "GetObjectLocal");
        bindService<accessObjectLocal<true>>(lua, *this, "SetObjectLocal");
        bindService<setPlayerGlobal>(lua, *this, "SetCharacterGlobal");
        bindService<setScope<true>>(lua, *this, "SetGlobalScope");

        const int services = lua_gettop(lua) - 1;
        loadText(lua, initScript, "morrowind/mwscript/init.lua");
        lua_pushvalue(lua, -2);
        for (const auto& [source, path] : { std::pair{ characterScript, "commands/character.lua" },
                 std::pair{ worldScript, "commands/world.lua" }, std::pair{ queriesScript, "functions/queries.lua" },
                 std::pair{ crimeScript, "commands/crime.lua" } })
        {
            loadText(lua, source, path);
            call(lua, 0, 1);
        }
        lua_newtable(lua);
        for (const auto* name : { "MorrowindActorService", "ContactService" })
        {
            lua_getfield(lua, services, name);
            lua_setfield(lua, -2, name);
        }
        mView.push(lua, mClock);
        mView.mCrime.push(lua);
        mView.mRegisterDialogue.push(lua);
        LuaV2::Math::pushVector3Library(lua);
        mView.mInventoryService.push(lua);
        // Result source is supplied exclusively by the server's ordered INFO records.
        lua_newtable(lua);
        bindService<dialogueText<false>>(lua, *this, "Format");
        bindService<dialogueText<true>>(lua, *this, "Execute");
        bindService<dialogueGlobal>(lua, *this, "Global");
        lua_getfield(lua, services, "TimeService");
        lua_setfield(lua, -2, "Time");
        loadText(lua, mapScript, "commands/map.lua");
        lua_newtable(lua);
        LuaV2::pushActorOperations(lua, mView);
        mView.mReplicationService.push(lua);
        lua_setfield(lua, -2, "ReplicationService");
        constexpr const LuaV2::RecordType* locations[]{ &LuaV2::MorrowindRecords::Cell };
        LuaV2::RecordService::pushCollections(lua, mView, locations);
        call(lua, 2, 1);

        lua_getfield(lua, services, "WeatherService");
        mView.mRest.push(lua);
        lua_getfield(lua, services, "CombatService");
        call(lua, 16, 2);
        mContextMethods = RegistryRef(lua, -1);
        lua_pop(lua, 1);
        mFactionNames = RegistryRef(lua, -1);
        lua_pop(lua, 1);
    }

    void Runtime::pushContext(lua_State* lua, Invocation& frame)
    {
        lua_newtable(lua);
        pushString(lua, frame.mScript);
        lua_setfield(lua, -2, "Script");
        pushString(lua, frame.mReference);
        lua_setfield(lua, -2, "Reference");
        mView.push(lua, frame.mTarget);
        lua_setfield(lua, -2, "Target");
        mView.push(lua, frame.mOwner);
        lua_setfield(lua, -2, "Owner");
        mView.push(lua, frame.mPlayer);
        lua_setfield(lua, -2, "Player");
        mView.push(lua, frame.mActor);
        lua_setfield(lua, -2, "Actor");
        lua_pushnumber(lua, mSeconds);
        lua_setfield(lua, -2, "DeltaTime");
        lua_pushboolean(lua, frame.mActivation);
        lua_setfield(lua, -2, "OnActivate");
        const bool interacting = frame.mPlayer && frame.mPlayer->mState.mInteraction.has_value();
        lua_pushboolean(lua, interacting);
        lua_setfield(lua, -2, "MenuMode");

        bool speaking = false;
        if (frame.mPlayer && frame.mPlayer->mState.mSpeech)
        {
            const auto& speaker = frame.mPlayer->mState.mSpeech->mSpeaker;
            speaking = speaker.empty() || (frame.mTarget && speaker == frame.mTarget->mState.mId);
        }
        lua_pushboolean(lua, speaking);
        lua_setfield(lua, -2, "IsSpeaking");
        lua_pushboolean(lua, frame.mActor && mTemporary[frame.mPlayer->mState.mCharacter]["cell"] != LuaV2::Value(frame.mActor->mState.mParent));
        lua_setfield(lua, -2, "CellChanged");

        // First-party scripts supply methods backed by their own gameplay state.
        mContextMethods.push(lua);
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            lua_pushvalue(lua, -2);
            lua_pushvalue(lua, -2);
            lua_rawset(lua, -6);
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        bindContext<resolve>(lua, *this, "Resolve");
        bindContext<resolveReference>(lua, *this, "ResolveReference");
        bindContext<getLocal>(lua, *this, "GetLocal");
        bindContext<setLocal>(lua, *this, "SetLocal");
        bindContext<getGlobal>(lua, *this, "GetGlobal");
        bindContext<setGlobal>(lua, *this, "SetGlobal");
        bindContext<isRunning>(lua, *this, "IsRunning");
        bindContext<setRunning>(lua, *this, "SetRunning");
        bindContext<travel>(lua, *this, "Travel");
        bindContext<::MWScriptServer::prompt>(lua, *this, "Prompt");
        bindContext<button>(lua, *this, "GetButtonPressed");
        bindContext<::MWScriptServer::activate>(lua, *this, "Activate");
        bindContext<setProfile>(lua, *this, "SetProfile");
        bindContext<setDisabled>(lua, *this, "SetDisabled");
        bindContext<hasSpell>(lua, *this, "HasSpell");
        bindContext<itemCount>(lua, *this, "GetItemCount");
        bindContext<changeItems>(lua, *this, "ChangeItems");
        lua_setreadonly(lua, -1, true);
    }

    namespace
    {
        int resolveReference(lua_State* lua)
        {
            auto& frame = current(lua);
            auto& world = frame.mEngine.mWorld;
            const bool subject = lua_isnoneornil(lua, 2);
            const std::string_view id = subject ? std::string_view(frame.mReference) : checkString(lua, 2);
            auto live = subject ? frame.mTarget : frame.mEngine.find(frame.mPlayer, id);
            if (live && live->mState.mParent.starts_with("inventory:"))
            {
                const auto inventory = world.find(live->mState.mParent);
                live = inventory ? world.find(inventory->mState.mParent) : nullptr;
            }
            std::optional<LuaV2::ReferenceSnapshot> result;
            if (live)
                result = world.lookupReference(live->mState.mId, frame.mActor);
            else if (!id.empty() && world.mPlacementsForRecord)
            {
                const auto record = lower(id);
                for (const auto number : world.mPlacementsForRecord(record))
                {
                    const auto ref = world.lookupReference(std::to_string(number), frame.mActor);
                    if (!ref || ref->mRecord != record)
                        continue;
                    if (!result)
                        result = ref;
                    if (frame.mActor && ref->mCell == frame.mActor->mState.mParent)
                    {
                        result = ref;
                        break;
                    }
                }
            }
            if (!result)
                Log(Debug::Warning) << "MWScript: unresolved spatial reference " << id;
            LuaV2::pushReference(lua, result);
            return 1;
        }

        int resolve(lua_State* lua)
        {
            auto& frame = current(lua);
            frame.mEngine.mView.push(lua, frame.mEngine.find(frame.mPlayer, checkString(lua, 2)));
            return 1;
        }

        int getLocal(lua_State* lua)
        {
            auto& frame = current(lua);
            const auto& locals = frame.mProgram.mLocals;
            const auto name = lower(checkString(lua, 2));
            const int index = locals.getIndex(name);
            switch (locals.getType(name))
            {
                case 's': lua_pushnumber(lua, frame.getLocalShort(index)); break;
                case 'l': lua_pushnumber(lua, frame.getLocalLong(index)); break;
                case 'f': lua_pushnumber(lua, frame.getLocalFloat(index)); break;
                default: throw std::runtime_error("Unknown MWScript local " + name);
            }
            return 1;
        }

        int setLocal(lua_State* lua)
        {
            auto& frame = current(lua);
            const auto& locals = frame.mProgram.mLocals;
            const auto name = lower(checkString(lua, 2));
            const int index = locals.getIndex(name);
            switch (locals.getType(name))
            {
                case 's': frame.setLocalShort(index, checkInteger<int>(lua, 3)); break;
                case 'l': frame.setLocalLong(index, checkInteger<int>(lua, 3)); break;
                case 'f': frame.setLocalFloat(index, static_cast<float>(checkNumber(lua, 3))); break;
                default: throw std::runtime_error("Unknown MWScript local " + name);
            }
            return 0;
        }

        int getGlobal(lua_State* lua)
        {
            lua_pushnumber(lua, current(lua).global(checkString(lua, 2)));
            return 1;
        }

        int setGlobal(lua_State* lua)
        {
            current(lua).setGlobal(checkString(lua, 2), checkNumber(lua, 3));
            return 0;
        }

        int isRunning(lua_State* lua)
        {
            auto& frame = current(lua);
            const auto name = lower(checkString(lua, 2));
            auto& state = frame.mEngine.storage(frame.mPlayer, name, false);
            auto it = state.find("running/" + name);
            lua_pushboolean(lua, it != state.end() && it->second == LuaV2::Value(true));
            return 1;
        }

        int setRunning(lua_State* lua)
        {
            auto& frame = current(lua);
            const auto name = lower(checkString(lua, 2));
            if (!frame.mEngine.mCatalog.mScripts.contains(name))
                throw std::runtime_error("Missing script " + name);
            frame.mEngine.storage(frame.mPlayer, name, false)["running/" + name] = checkBoolean(lua, 3);
            frame.mEngine.mWorld.mSimulationDirty = true;
            return 0;
        }

        int travel(lua_State* lua)
        {
            auto& frame = current(lua);
            auto& world = frame.mEngine.mWorld;
            LuaV2::Destination destination{ std::string(checkString(lua, 6)),
                { float(checkNumber(lua, 2)), float(checkNumber(lua, 3)), float(checkNumber(lua, 4)) },
                float(std::remainder(checkNumber(lua, 5), 360.) * std::numbers::pi / 180), true };
            if (!frame.mTarget || !world.mTravel || !world.mTravel(frame.mTarget, destination))
                throw std::runtime_error("Unable to place " + frame.mReference + " in " + destination.mCell);
            return 0;
        }

        Invocation& personal(lua_State* lua)
        {
            auto& frame = current(lua);
            if (!frame.mActor)
                throw std::runtime_error("MWScript requires a character");
            return frame;
        }

        int prompt(lua_State* lua)
        {
            auto& frame = personal(lua);
            const std::string type(checkString(lua, 2));
            std::vector<std::string> labels;
            if (type == "Race" || type == "Class" || type == "BirthSign")
                labels = { "OK", "Back" };
            else if (type == "Voice")
                labels.emplace_back(checkString(lua, 4));
            else if (type == "Name")
                labels.emplace_back("OK");
            else if (type != "Review" && type != "Message")
                throw std::runtime_error("Unknown MWScript prompt " + type);
            const bool interview = (type == "Class" || type == "BirthSign" || type == "Review") && frame.mTarget
                && LuaV2::isA(frame.mTarget->mState.mKind, "Actor");
            frame.mEngine.prompt(frame.mPlayer, type, std::string(checkString(lua, 3)), std::move(labels),
                frame.mTarget && (type == "Voice" || interview) ? frame.mTarget->mState.mId : "");
            return 0;
        }

        int button(lua_State* lua)
        {
            auto& frame = personal(lua);
            auto& temp = frame.mEngine.mTemporary[frame.mPlayer->mState.mCharacter];
            auto entry = temp.extract("button");
            lua_pushnumber(lua, entry.empty() ? -1 : std::get<double>(entry.mapped()));
            return 1;
        }

        int activate(lua_State* lua)
        {
            auto& frame = current(lua);
            frame.mApply = frame.mActivation;
            return 0;
        }

        int setProfile(lua_State* lua)
        {
            auto& frame = personal(lua);
            const std::string key(checkString(lua, 2));
            const bool enabled = checkBoolean(lua, 3);
            frame.mActor->mMechanics["MWProfile"][key] = enabled;
            frame.mEngine.mWorld.setAttribute(frame.mActor, key, enabled, true);
            frame.mEngine.mWorld.mSimulationDirty = true;
            return 0;
        }

        std::vector<ObjectPtr> items(Invocation& frame, const std::string& id)
        {
            if (!frame.mTarget)
                throw std::runtime_error("Missing MWScript inventory target");
            std::vector<ObjectPtr> matches;
            const auto parent = "inventory:" + frame.mTarget->mState.mId;
            for (const auto& [key, node] : frame.mEngine.mWorld.objects())
                if (node->mState.mParent == parent && node->mState.mStack && recordId(node) == id)
                    matches.push_back(node);
            return matches;
        }

        int setDisabled(lua_State* lua)
        {
            auto& frame = current(lua);
            const bool disabled = checkBoolean(lua, 2);
            if (frame.mTarget)
                frame.mEngine.mWorld.setAttribute(frame.mTarget, "Disabled", disabled, true);
            else if (!frame.mReference.empty() && frame.mReference != "player")
            {
                // Startup scripts often refer to persistent NPCs before their cell has streamed in.
                frame.mEngine.mClock->mMechanics["MWPendingEnable"][frame.mReference] = disabled;
                frame.mEngine.mWorld.mSimulationDirty = true;
            }
            return 0;
        }

        int hasSpell(lua_State* lua)
        {
            auto& frame = current(lua);
            auto& world = frame.mEngine.mWorld;
            auto bag = frame.mTarget ? world.find("inventory:" + frame.mTarget->mState.mId) : nullptr;
            lua_pushboolean(lua, bag && world.mInventorySystem && world.mInventorySystem->knowsSpell(bag, lower(checkString(lua, 2))));
            return 1;
        }

        int itemCount(lua_State* lua)
        {
            double count = 0;
            for (const auto& node : items(current(lua), lower(checkString(lua, 2))))
                count += node->mState.mStack->mCount;
            lua_pushnumber(lua, count);
            return 1;
        }

        int changeItems(lua_State* lua)
        {
            auto& frame = current(lua);
            auto& world = frame.mEngine.mWorld;
            const auto id = lower(checkString(lua, 2));
            int amount = checkInteger<int>(lua, 3);
            if (!frame.mTarget || !world.mExecuteInventory)
                throw std::runtime_error("Missing MWScript inventory");
            const auto& actor = frame.mTarget->mState.mId;
            if (amount > 0 && !world.mExecuteInventory(actor, { LuaV2::InventoryAction::Create, "record:" + id,
                    {}, {}, static_cast<unsigned>(amount) }, true))
                throw std::runtime_error("Cannot add " + id);
            if (amount < 0)
            {
                for (const auto& node : items(frame, id))
                {
                    const auto count = std::min(node->mState.mStack->mCount, static_cast<unsigned>(-double(amount)));
                    if (!world.mExecuteInventory(actor, { LuaV2::InventoryAction::Destroy, node->mState.mId, {}, {},
                            count, node->mState.mRevision }, true))
                        throw std::runtime_error("Cannot remove " + id);
                    amount += count;
                    if (!amount)
                        break;
                }
            }
            return 0;
        }
    }
}
