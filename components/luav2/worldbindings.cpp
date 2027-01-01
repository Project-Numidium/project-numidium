#include "worldbindings.hpp"
#include "sessionrules.hpp"
#include "persistenceservice.hpp"

#include "bundle.hpp"
#include "call.hpp"
#include "morrowindrecords.hpp"
#include "recordservice.hpp"
#include "inventoryservice.hpp"
#include "replicationservice.hpp"

#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/navigation/navigator.hpp>

#include <components/debug/debuglog.hpp>
#include <luav2/activationrules.hpp>

#include <algorithm>
#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getObject(lua_State* lua);
        int getCells(lua_State* lua);
        int getCell(lua_State* lua);
        int getPlayers(lua_State* lua);
        int getGameSetting(lua_State* lua);
    }

    WorldBindings::WorldBindings(Runtime& runtime, std::shared_ptr<World> world)
        : mRuntime(runtime)
        , mWorld(std::move(world))
    {
        mInbox = mWorld->observe();
        mInbox->mActivationResolved = [this](std::string_view target, ActivationDecision decision,
                                          ActivationFailure failure) { resolveActivation(target, decision, failure); };
        mInbox->mTravelStarting = [this](const ObjectPtr& target) {
            mTravelStarting.emit([&](lua_State* lua) { push(lua, target); });
        };
    }

    WorldBindings::~WorldBindings()
    {
        if (mWorld->authority())
        {
            mWorld->mReplication.clearRules();
            mWorld->mSimulate = {};
            mWorld->mPausedStep = {};
            mWorld->mPlaceActors = {};
            mWorld->mCombatEnabled = false;
            mWorld->mTimePassage = {};
            mWorld->mRestAction = {};
            mWorld->mReachBonus = {};
            mWorld->mCanInteract = {};
            mWorld->mInteractionRule = {};
            mWorld->mInteract = {};
            mWorld->mVoice = {};
            mWorld->mInventoryRule = {};
            mWorld->mInterceptPickup = {};
            mWorld->mEquipmentCoverage = {};
            mWorld->mEquipmentRequested = {};
            mWorld->mEquipmentChanged = {};
            mWorld->mItemTaken = {};
            mWorld->mProjectViewerData = {};
            mWorld->mCalculateLoad = {};
        }
    }

    void WorldBindings::registerServices(Role role, std::string_view localPlayer)
    {
        mLocalPlayer = localPlayer;
        mRuntime.registerService(role, "WorldService", [&](lua_State* lua) {
            registerObject(lua);
            if (const auto* policy = sessionRules(mWorld->mRecords); policy && !policy->mObjectViews.empty())
            {
                loadText(lua, policy->mObjectViews, "session object views");
                lua_newtable(lua);
                mObjectActions = RegistryRef(lua, -1);
                call(lua, 1, 1);
                mObjectFactory = RegistryRef(lua, -1);
                lua_pop(lua, 1);
            }
            lua_pushlightuserdata(lua, this);
            setFunction<getObject>(lua, "GetObjectById", 1);
            lua_pushlightuserdata(lua, this);
            setFunction<getCells>(lua, "GetCells", 1);
            lua_pushlightuserdata(lua, this);
            setFunction<getCell>(lua, "GetCell", 1);
            mAdded.push(lua);
            lua_setfield(lua, -2, "ObjectAdded");
            mRemoved.push(lua);
            lua_setfield(lua, -2, "ObjectRemoved");
        });
        registerPersistence(mRuntime, *this, role);
        registerReplication(mRuntime, *this);
        const auto* rules = sessionRules(mWorld->mRecords);
        if (!rules || !rules->mInventory.empty())
            registerInventoryService(mRuntime, *this);
        if (!rules)
        {
            registerInteractionService(mRuntime, *this);
        }
        mRuntime.registerService(role, "RecordService", [&](lua_State* lua) {
            RecordService::registerService(lua, *this);
        });
        mRuntime.registerService(role, "PlayerService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, this);
            setFunction<getPlayers>(lua, "GetPlayers", 1);
            push(lua, mWorld->find(localPlayer));
            lua_setfield(lua, -2, "LocalPlayer");
            if (role == Role::Server)
            {
                mCharacterDied.push(lua);
                lua_setfield(lua, -2, "CharacterDied");
            }
            mJoined.push(lua);
            lua_setfield(lua, -2, "PlayerAdded");
            mLeft.push(lua);
            lua_setfield(lua, -2, "PlayerRemoved");
        });
    }

    void WorldBindings::registerGame(lua_State* lua, const Bundle& scripts)
    {
        lua_newtable(lua);
        pushReplicationScopes(lua);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "Enum");
        registerGameRecords(lua, scripts);
    }

    float WorldBindings::itemReachFor(const ObjectPtr& actor)
    {
        return itemReach(world().mActivationDistance, actor->mState.mBounds.mRadius) + reachBonus(actor);
    }

    float WorldBindings::reachBonus(const ObjectPtr& actor, const ObjectPtr& target)
    {
        if (!actor || !mReachBonus)
            return 0.f;

        WorldEvaluation guard(world());
        float bonus = 0.f;
        try
        {
            runProtected(mReachBonus.state(), [&](lua_State* lua) {
                mReachBonus.push(lua);
                push(lua, actor);
                push(lua, target);
                call(lua, 2, 1);
                const float value = static_cast<float>(checkNumber(lua, -1));
                if (std::isfinite(value) && value > 0.f)
                    bonus = value;
            });
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "Interaction reach check failed: " << error.what();
        }
        return bonus;
    }

    void WorldBindings::registerGameRecords(lua_State* lua, const Bundle& scripts)
    {
        if (sessionRules(scripts.mRecords) || !std::ranges::any_of(scripts.mContentNames,
                [](const auto& file) { return Misc::StringUtils::ciEqual(file, "Morrowind.esm"); }))
            return;

        loadText(lua, sTes3Reach, "morrowind/interaction_reach.lua");
        call(lua, 0, 1);
        mReachBonus = RegistryRef(lua, -1);
        lua_pop(lua, 1);
        if (mWorld->authority())
            mWorld->mReachBonus = [this](const ObjectPtr& actor, const ObjectPtr& target) {
                return reachBonus(actor, target);
            };

        lua_newtable(lua);
        MorrowindRecords::pushCollections(lua, *this);
        lua_setfield(lua, -2, "Records");
        MorrowindRecords::pushEnums(lua);
        lua_setfield(lua, -2, "Enum");
        if (mWorld->authority())
        {
            lua_pushlightuserdata(lua, this);
            setFunction<getGameSetting>(lua, "GetGameSetting", 1);
            mCrime.push(lua);
            lua_getfield(lua, -1, "Public");
            lua_remove(lua, -2);
            lua_setfield(lua, -2, "Crime");
            mDialogueEngine.push(lua);
            lua_getfield(lua, -1, "Journal");
            lua_getfield(lua, -1, "Public");
            lua_setfield(lua, -4, "Journal");
            lua_pop(lua, 2);
        }
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "Morrowind");
    }

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        int getObject(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto key = checkString(lua, 2);
            view.push(lua, view.world().resolve(key));
            return 1;
        }

        int getCells(lua_State* lua)
        {
            bindings(lua).pushList(lua, Kind::Cell);
            return 1;
        }

        int getCell(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto key = checkString(lua, 2);
            for (const auto& [id, object] : view.world().objects())
            {
                const auto& state = object->mState;
                if (state.mKind == Kind::Cell && (id == key || Misc::StringUtils::ciEqual(state.mName, key)))
                {
                    view.push(lua, object);
                    return 1;
                }
            }
            lua_pushnil(lua);
            return 1;
        }

        int getPlayers(lua_State* lua)
        {
            bindings(lua).pushList(lua, Kind::Player);
            return 1;
        }

        int getGameSetting(lua_State* lua)
        {
            const auto& settings = bindings(lua).world().mGameSettings;
            const auto entry = settings.find(Misc::StringUtils::lowerCase(checkString(lua, 1)));
            if (entry == settings.end())
            {
                lua_pushnil(lua);
                return 1;
            }
            const auto& value = entry->second;
            if (const auto* text = std::get_if<std::string>(&value))
                pushString(lua, *text);
            else
                lua_pushnumber(lua, std::get<double>(value));
            return 1;
        }
    }

    void WorldBindings::pushList(lua_State* lua, Kind kind, std::string_view parent)
    {
        lua_newtable(lua);
        int count = 0;
        for (const auto& [id, node] : mWorld->objects())
        {
            if (parent.empty() ? node->mState.mKind != kind : node->mState.mParent != parent)
                continue;
            push(lua, node);
            lua_rawseti(lua, -2, ++count);
        }
    }

    RuntimeSignal& WorldBindings::signal(const ObjectPtr& object, bool attribute, std::string_view key)
    {
        if (key.empty() || key.size() > 64)
            throw std::invalid_argument("Expected a property or attribute name of 1 to 64 bytes");
        auto& signals = mHandles.at(object.get()).mSignals;
        const auto name = std::make_pair(attribute, std::string(key));
        if (auto found = signals.find(name); found != signals.end())
            return *found->second;
        if (signals.size() >= 64)
            throw std::runtime_error("Object signal limit reached");
        auto& result = mRuntime.createSignal();
        signals.emplace(name, &result);
        return result;
    }

    void WorldBindings::setFocus(const ObjectPtr& target)
    {
        if (mFocus == target)
            return;
        mFocus = target;
        mFocusChanged.emit([&](lua_State* lua) { push(lua, target); });
    }

    void WorldBindings::dispatch()
    {
        if (mInitializeInventory.state() && !mWorld->mPendingInventories.empty())
        {
            // World and character restores finish before dispatch. Never reroll a saved bag.
            const auto pending = std::exchange(mWorld->mPendingInventories, {});
            struct Initialization
            {
                World& mWorld;
                ~Initialization() { mWorld.mInitializingInventory = false; }
            } guard{ *mWorld };
            mWorld->mInitializingInventory = true;
            runProtected(mInitializeInventory.state(), [&](lua_State* lua) {
                for (const auto& id : pending)
                {
                    auto actor = mWorld->find(id);
                    auto bag = mWorld->find("inventory:" + id);
                    if (!actor || !bag || bag->mState.mResolved)
                        continue;
                    mInitializeInventory.push(lua);
                    push(lua, actor);
                    mInventoryService.push(lua);
                    call(lua, 2, 0);
                    bag->mPrivate["LoadoutInitialized"] = true;
                }
            });
        }
        for (const auto& activation : std::exchange(mInbox->mActivations, {}))
            dispatchActivation(activation);
        for (const auto& message : std::exchange(mInbox->mRemoteEvents, {}))
            dispatchRemote(message);
        for (const auto& transaction : std::exchange(mInbox->mTransactions, {}))
            dispatchInventoryTransaction(transaction);
        while (!mInbox->mResults.empty())
        {
            const auto result = mInbox->mResults.front();
            mInbox->mResults.pop_front();
            mInventoryResolved.emit([&](lua_State* lua) {
                lua_newtable(lua);
                lua_pushnumber(lua, result.mSequence);
                lua_setfield(lua, -2, "Sequence");
                lua_pushboolean(lua, result.mApplied);
                lua_setfield(lua, -2, "Applied");
                lua_setreadonly(lua, -1, true);
            });
        }
        using Type = World::Event::Type;
        std::set<ObjectPtr> changedStats;
        for (const auto& event : std::exchange(mInbox->mEvents, {}))
        {
            const auto& object = event.mObject;
            if (object->mValid && object->mState.mKind == Kind::Inventory && object->mState.mResolved
                && (event.mType == Type::Added || (event.mType == Type::Property && event.mKey == "IsResolved")))
            {
                const auto player = mWorld->find(mLocalPlayer);
                if (player && object->mState.mParent != player->mState.mActor)
                    mInventoryOpened.emit([&](lua_State* lua) { push(lua, object); });
            }
            if (event.mType == Type::InteractionEnded)
            {
                mInteractionEnded.emitArguments([&](lua_State* lua) {
                    push(lua, object);
                    pushString(lua, event.mKey);
                    return 2;
                });
                continue;
            }
            if (event.mType == Type::Consumed)
            {
                mItemConsumed.emit([&](lua_State* lua) {
                    lua_newtable(lua);
                    push(lua, object);
                    lua_setfield(lua, -2, "Actor");
                    push(lua, mWorld->record(event.mKey));
                    lua_setfield(lua, -2, "Record");
                    lua_setreadonly(lua, -1, true);
                });
                continue;
            }
            if (event.mType == Type::Added || event.mType == Type::Removed)
            {
                const bool added = event.mType == Type::Added;
                if (added && !object->mValid)
                    continue;
                const auto argument = [&](lua_State* lua) { push(lua, object); };
                (added ? mAdded : mRemoved).emit(argument);
                if (object->mState.mKind == Kind::Player)
                    (added ? mJoined : mLeft).emit(argument);
                if (!added)
                {
                    if (auto entry = mHandles.extract(object.get()))
                        for (const auto& [name, signal] : entry.mapped().mSignals)
                            signal->invalidate();
                }
                continue;
            }

            const auto handle = mHandles.find(object.get());
            if (!object->mValid || handle == mHandles.end())
                continue;
            if (!handle->second.mStatChanges.empty()
                && (event.mType == Type::Attribute || event.mKey == "Morrowind.Stats"))
                changedStats.insert(object);
            const auto& signals = handle->second.mSignals;
            // A single subscription can follow a changing selection without allocating
            // one signal for every possible field on every object it passes over.
            if (!signals.empty() && (event.mType == Type::Attribute || event.mType == Type::Property))
                if (const auto changed = signals.find({ false, "Changed" }); changed != signals.end())
                    changed->second->emit(std::string_view(event.mKey));
            const auto it = signals.find({ event.mType == Type::Attribute, event.mKey });
            if (it == signals.end())
                continue;
            if (event.mItem)
                it->second->emit([&](lua_State* lua) { push(lua, event.mItem); });
            else
                it->second->emit();
        }

        // A skill increase can change the base, effective value and progress in one transaction.
        for (const auto& actor : changedStats)
        {
            if (!actor->mValid)
                continue;
            auto& handle = mHandles.at(actor.get());
            for (auto& [name, changed] : handle.mStatChanges)
                if (changed())
                    handle.mSignals.at({ false, "Stats." + name })->emit();
        }
    }
}
