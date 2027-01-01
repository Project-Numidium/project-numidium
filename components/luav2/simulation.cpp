#include "simulation.hpp"
#include <components/obscript/runtime.hpp>
#include "sessionrules.hpp"
#include <components/misc/vector.hpp>

#include "call.hpp"
#include "combat.hpp"
#include "inventory.hpp"
#include "movement.hpp"
#include "morrowindrecords.hpp"
#include "weatherservice.hpp"
#include "datatypes/math.hpp"
#include "worldbindings.hpp"
#include <components/debug/debuglog.hpp>
#include <components/physics/characterworld.hpp>
#include <components/navigation/navigator.hpp>
#include <components/navigation/steering.hpp>
#include <components/misc/mathutil.hpp>
#include <luav2/timerules.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        constexpr char pauseType[] = "LuaV2.SimulationPause";
        using PauseHandle = std::shared_ptr<World::SimulationPause>;
        int requestPause(lua_State* lua);
        int renderTime(lua_State* lua);
        int releasePause(lua_State* lua);
        void placePendingActors(WorldBindings& view);
        void stepIdleActors(WorldBindings& view, float dt);
        int getAnimationKeys(lua_State* lua);
        int getAnimationEvents(lua_State* lua);
        int getAnimationVelocity(lua_State* lua);
        int sampleAttachment(lua_State* lua);
        int getActive(lua_State* lua);
        int getActiveCells(lua_State* lua);
        int getObjectsInRadius(lua_State* lua);
        template <bool Standing, bool Trigger = false>
        int getContactActors(lua_State* lua);
        int setCellPinned(lua_State* lua);
        int resolvePlacement(lua_State* lua);
        int voice(lua_State* lua);
        int turnTowards(lua_State* lua);
        int moveRelative(lua_State* lua);
        int move(lua_State* lua);
        int spawn(lua_State* lua);
        int destroy(lua_State* lua);
        int reset(lua_State* lua);
        int wanderPoint(lua_State* lua);
        int canInteract(lua_State* lua);
        int approveTime(lua_State* lua);
        int notifyTime(lua_State* lua);
        int allowRest(lua_State* lua);
        int requestAutosave(lua_State* lua);
        int relocateActor(lua_State* lua);
        int setAdvancingTime(lua_State* lua);
        int occupied(lua_State* lua);
        int crossings(lua_State* lua);
        int follow(lua_State* lua);
        int identity(lua_State* lua);
        int playerForActor(lua_State* lua);
        int characterDied(lua_State* lua);
        int readGlobal(lua_State* lua);
        int setLinkedPathPoints(lua_State* lua);
        int markerPlacement(lua_State* lua);
        int teleportPlayer(lua_State* lua);
        int mark(lua_State* lua);
        int leveled(lua_State* lua);
    }

    void registerSimulation(Runtime& runtime, WorldBindings& view, Role role, bool privateWorld)
    {
        auto& world = view.world();
        const auto* rules = sessionRules(world.mRecords);
        const auto simulationState = world.find("simulation");
        if (!simulationState)
            throw std::logic_error("A world session requires the SERVER simulation state");
        RegistryRef advance;
        RegistryRef beginTimePassage;
        runtime.registerService(role, "TimeService", [&](lua_State* lua) {
            RuntimeSignal* passed = nullptr;
            if (rules)
            {
                rules->pushFunction(lua, "Calendar");
                lua_pushvalue(lua, -2);
                view.push(lua, simulationState);
                call(lua, 2, 0);
            }
            if (role == Role::Server)
            {
                auto& paused = runtime.createSignal();
                paused.push(lua);
                lua_setfield(lua, -2, "PausedStep");
                world.mPausedStep = [&paused](double seconds) { paused.emit(seconds); };
                passed = &runtime.createSignal();
                passed->push(lua);
                lua_setfield(lua, -2, "TimePassed");
                if (rules)
                    return;
                auto& passage = runtime.createSignal();
                auto& rest = runtime.createSignal();
                passage.push(lua);
                lua_setfield(lua, -2, "OnTimePassageRequested");
                rest.push(lua);
                lua_setfield(lua, -2, "OnRestRequested");
                loadText(lua, sTimeRules, "morrowind/time.lua");
                lua_pushvalue(lua, -2);
                lua_pushboolean(lua, privateWorld);
                call(lua, 2, 0);
                world.mTimePassage = [&passage](std::string_view source) { return passage.approve(source); };
                world.mRestAction = [&rest](std::string_view source) { return rest.approve(source); };
                view.mTime = RegistryRef(lua, -1);
            }
            else
            {
                if (luaL_newmetatable(lua, pauseType))
                {
                    lua_newtable(lua);
                    setFunction<releasePause>(lua, "Release");
                    lua_setreadonly(lua, -1, true);
                    lua_setfield(lua, -2, "__index");
                    lua_pushboolean(lua, false);
                    lua_setfield(lua, -2, "__metatable");
                    lua_setreadonly(lua, -1, true);
                }
                lua_pop(lua, 1);
                lua_pushlightuserdata(lua, privateWorld ? &world : nullptr);
                setFunction<requestPause>(lua, "Pause", 1);
            }
            if (rules)
                return;
            loadText(lua, sCalendar, "morrowind/calendar.lua");
            lua_pushvalue(lua, -2);
            view.push(lua, simulationState);
            lua_pushboolean(lua, role == Role::Server);
            lua_pushlightuserdata(lua, &view);
            pushFunction<approveTime>(lua, 1);
            if (passed)
            {
                lua_pushlightuserdata(lua, passed);
                pushFunction<notifyTime>(lua, 1);
            }
            else
                lua_pushnil(lua);
            if (role == Role::Client)
            {
                lua_pushlightuserdata(lua, &view);
                pushFunction<renderTime>(lua, 1);
            }
            else
                lua_pushnil(lua);
            call(lua, 6, 2);
            if (role == Role::Server)
            {
                advance = RegistryRef(lua, -2);
                beginTimePassage = RegistryRef(lua, -1);
            }
            lua_pop(lua, 2);
        });
        const auto weatherStep = rules ? RegistryRef{} : registerWeatherService(runtime, view, role);
        if (rules && rules->mUseOBScript)
            runtime.registerService(Role::Server, "OBScriptService", OBScript::registerService);
        RegistryRef simulation;
        RegistryRef native;
        runtime.registerService(Role::Server, "SimulationService", [&](lua_State* lua) {
            auto& marker = runtime.createSignal();
            marker.push(lua);
            lua_setfield(lua, -2, "AnimationMarker");
            auto& airborne = runtime.createSignal();
            airborne.push(lua);
            lua_setfield(lua, -2, "AirborneStep");
            lua_pushlightuserdata(lua, &view);
            setFunction<setCellPinned>(lua, "SetCellPinned", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<resolvePlacement>(lua, "ResolvePlacement", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getObjectsInRadius>(lua, "GetObjectsInRadius", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getContactActors<true>>(lua, "GetActorsStandingOn", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getContactActors<false>>(lua, "GetActorsTouching", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getContactActors<false, true>>(lua, "GetActorsInTrigger", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getActiveCells>(lua, "GetActiveCells", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<setLinkedPathPoints>(lua, "SetLinkedPathPointsEnabled", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<markerPlacement>(lua, "GetMarkerPlacement", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<teleportPlayer>(lua, "TeleportPlayer", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<relocateActor>(lua, "RelocateActor", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<requestAutosave>(lua, "RequestAutosave", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getAnimationKeys>(lua, "GetAnimationKeys", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getAnimationEvents>(lua, "GetAnimationEvents", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getAnimationVelocity>(lua, "GetAnimationVelocity", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<sampleAttachment>(lua, "SampleAttachment", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<turnTowards>(lua, "TurnTowards", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<moveRelative>(lua, "MoveRelative", 1);
            if (rules)
            {
                rules->pushFunction(lua, "Simulation");
                view.push(lua, simulationState);
                view.mPersistenceService.push(lua);
                view.playerAdded().push(lua);
                call(lua, 3, 1);
                if (!rules->mScenario.empty())
                {
                    loadText(lua, rules->mScenario, "server scenario");
                    lua_insert(lua, -2);
                    view.push(lua, simulationState);
                    lua_pushvalue(lua, -4); // SimulationService under construction
                    lua_newtable(lua);
                    runtime.copyWorldServices(lua);
                    Math::pushVector3Library(lua);
                    lua_pushlightuserdata(lua, &view);
                    pushFunction<move>(lua, 1);
                    if (rules->mUseOBScript)
                        OBScript::pushContext(lua);
                    call(lua, rules->mUseOBScript ? 7 : 6, 1);
                }
            }
            else
            {
                simulation = RegistryRef(lua, -1);
                loadText(lua, sSimulation, "morrowind/simulation.lua");
                lua_pushvalue(lua, -2);
                advance.push(lua);
                view.push(lua, simulationState);
                lua_newtable(lua);
                lua_pushlightuserdata(lua, &view);
                setFunction<getActive>(lua, "Active", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<occupied>(lua, "Occupied", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<allowRest>(lua, "AllowRest", 1);
                beginTimePassage.push(lua);
                lua_setfield(lua, -2, "BeginTimePassage");
                lua_pushlightuserdata(lua, &view);
                setFunction<setAdvancingTime>(lua, "SetAdvancingTime", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<requestAutosave>(lua, "RequestAutosave", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<canInteract>(lua, "CanInteract", 1);
                view.mActivationRejected.push(lua);
                lua_setfield(lua, -2, "ActivationRejected");
                view.mReplicationService.push(lua);
                lua_setfield(lua, -2, "ReplicationService");
                lua_pushlightuserdata(lua, &view);
                setFunction<crossings>(lua, "Crossings", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<follow>(lua, "Follow", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<identity>(lua, "Identity", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<playerForActor>(lua, "PlayerForActor", 1);
                lua_pushboolean(lua, privateWorld);
                lua_setfield(lua, -2, "IsPrivate");
                view.mCharacterDied.push(lua);
                lua_setfield(lua, -2, "CharacterDied");
                lua_pushlightuserdata(lua, &view);
                setFunction<characterDied>(lua, "NotifyDeath", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<readGlobal>(lua, "ReadGlobal", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<mark>(lua, "Mark", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<leveled>(lua, "Leveled", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<move>(lua, "Move", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<voice>(lua, "Voice", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<spawn>(lua, "Spawn", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<destroy>(lua, "Destroy", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<reset>(lua, "Reset", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<wanderPoint>(lua, "WanderPoint", 1);
                lua_newtable(lua);
                for (const auto& [key, value] : view.world().mGameSettings)
                {
                    if (const auto* number = std::get_if<double>(&value))
                    {
                        lua_pushnumber(lua, *number);
                        lua_setfield(lua, -2, key.c_str());
                    }
                }
                lua_setfield(lua, -2, "Settings");
                native = RegistryRef(lua, -1);
                Math::pushVector3Library(lua);
                weatherStep.push(lua);
                view.mDialogueEngine.push(lua);
                call(lua, 7, 2);
                view.mPlacementRule = RegistryRef(lua, -1);
                lua_pop(lua, 1);
                world.mPlaceActors = [&view] { placePendingActors(view); };
            }
            view.mStepSimulation = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            world.mSimulate = [&view, &marker, &airborne, &world, rules](double seconds) {
                view.mMovedActors.clear();
                view.mCellActors.clear();
                if (view.mNavigationTiles)
                    view.mNavigationTiles->beginStep();
                try
                {
                    runProtected(view.mStepSimulation.state(), [&](lua_State* state) {
                        view.mStepSimulation.push(state);
                        lua_pushnumber(state, seconds);
                        call(state, 1, 0);
                    });
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Error) << "World simulation step failed: " << e.what();
                }
                if (!rules)
                {
                    stepCombat(view, seconds);
                    stepIdleActors(view, static_cast<float>(seconds));
                }
                else
                    world.mCrossings.clear(); // Session policies without followers need no retained source cells.
                auto steps = std::exchange(world.mAirborneSteps, {});
                for (const auto& step : steps)
                {
                    if (!step.mActor->mValid || step.mActor->mState.mTravelSequence != step.mTravelSequence)
                        continue;
                    airborne.emitArguments([&](lua_State* state) {
                        view.push(state, step.mActor);
                        lua_pushnumber(state, step.mVerticalDelta);
                        lua_pushboolean(state, step.mWasGrounded);
                        lua_pushboolean(state, step.mGrounded);
                        lua_pushboolean(state, step.mLaunched);
                        lua_pushnumber(state, step.mSeconds);
                        return 6;
                    });
                }
                auto markers = std::exchange(world.mAnimationMarkers, {});
                for (const auto& id : markers)
                    marker.emit(std::string_view(id));
            };
        });
        if (rules)
            return;
        const auto combat = registerCombat(runtime, view, role, simulation, native);
        runtime.registerService(Role::Server, "CommandService", [&](lua_State* lua) {
            loadText(lua, sCommands, "commands.lua");
            lua_pushvalue(lua, -2);
            view.mReplicationService.push(lua);
            lua_pushboolean(lua, privateWorld);
            call(lua, 3, 1);

            // Only install the game vocabulary when the registry has a request endpoint.
            if (lua_istable(lua, -1))
            {
                loadText(lua, sConsole, "morrowind/console.lua");
                lua_pushvalue(lua, -2);
                combat.push(lua);
                view.mCrime.push(lua);
                MorrowindRecords::pushCollections(lua, view);
                Math::pushVector3Library(lua);
                view.mDialogueEngine.push(lua);
                call(lua, 6, 0);
            }
            lua_pop(lua, 1);
        });
    }

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        bool simulated(Kind kind)
        {
            return kind == Kind::NPC || kind == Kind::Creature || kind == Kind::Container;
        }

        int mark(lua_State* lua)
        {
            bindings(lua).world().mAnimationMarkers.emplace_back(checkString(lua, 1));
            return 0;
        }

        int playerForActor(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto actor = checkObject(lua, 1, view);
            view.push(lua, view.world().mReplication.player(actor->mState));
            return 1;
        }

        int characterDied(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto actor = checkObject(lua, 1, view);
            const auto player = view.world().mReplication.player(actor->mState);
            if (!player)
                return 0;

            const auto killer = lua_isnoneornil(lua, 2) ? ObjectPtr{} : checkObject(lua, 2, view);
            view.mCharacterDied.emitArguments([&](lua_State* state) {
                view.push(state, player);
                view.push(state, actor);
                view.push(state, killer);
                return 3;
            });
            return 0;
        }

        int readGlobal(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto player = checkObject(lua, 1, view);
            if (!view.world().mReadGlobal)
                return 0;
            lua_pushnumber(lua, view.world().mReadGlobal(player, std::string(checkString(lua, 2))));
            return 1;
        }

        int setLinkedPathPoints(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto object = checkObject(lua, 2, view);
            const bool enabled = checkBoolean(lua, 3);
            lua_pushboolean(lua, !world.mEvaluating && world.mSetLinkedPathPoints
                    && world.mSetLinkedPathPoints(object->mState, enabled));
            return 1;
        }

        int markerPlacement(lua_State* lua)
        {
            auto& world = bindings(lua).world();
            if (!world.mMarkerPlacement)
                return 0;
            const auto marker = world.mMarkerPlacement(checkString(lua, 2), checkString(lua, 3));
            if (!marker)
                return 0;
            Math::push(lua, Math::vector3(marker->mPosition));
            lua_pushnumber(lua, marker->mYaw);
            return 2;
        }

        int teleportPlayer(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto player = checkObject(lua, 2, view);
            const auto actor = world.find(player->mState.mActor);
            const bool useEntry = lua_isnoneornil(lua, 4);
            const Destination destination{ std::string(checkString(lua, 3)),
                useEntry ? Point{} : Math::readPoint(lua, 4, 1000000),
                lua_isnoneornil(lua, 5) ? 0.f : static_cast<float>(luaL_checknumber(lua, 5)), !useEntry, useEntry };
            lua_pushboolean(lua, player->mState.mKind == Kind::Player && actor && world.mTravel
                && world.mTravel(actor, destination));
            return 1;
        }

        int identity(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto target = checkObject(lua, 1, view);
            if (target->mState.mKind == Kind::Actor)
                for (const auto& [id, node] : view.world().objects())
                    if (node->mState.mKind == Kind::Player && node->mState.mActor == target->mState.mId)
                    {
                        pushString(lua, node->mState.mCharacter);
                        return 1;
                    }
            pushString(lua, target->mState.mId);
            return 1;
        }

        int crossings(lua_State* lua)
        {
            auto& view = bindings(lua);
            lua_newtable(lua);
            int index = 0;
            for (const auto& crossing : std::exchange(view.world().mCrossings, {}))
            {
                if (!crossing.mOrigin || !crossing.mLeader->mValid)
                    continue;
                lua_newtable(lua);
                view.push(lua, crossing.mLeader);
                lua_setfield(lua, -2, "Leader");
                view.push(lua, crossing.mOrigin);
                lua_setfield(lua, -2, "Origin");
                Math::push(lua, Math::vector3(crossing.mPosition));
                lua_setfield(lua, -2, "Position");
                lua_rawseti(lua, -2, ++index);
            }
            return 1;
        }

        bool relocate(WorldBindings& view, const ObjectPtr& actor, const std::string& cell, Point destination,
            std::optional<float> yaw = {})
        {
            auto& world = view.world();
            auto state = actor->mState;
            if ((state.mKind != Kind::Creature && state.mKind != Kind::NPC)
                || !world.mActiveCells.contains(cell) || !world.castFor(cell))
                return false;

            std::vector<Physics::Occupant> others;
            for (const auto& [id, node] : world.objects())
                if (node != actor && sharesSpace(cell, node->mState.mParent) && isSolidActor(node->mState)
                    && world.mReplication.interacts(actor, node))
                    others.push_back({ node->mState.mPosition, node->mState.mBounds });
            const auto settings = world.characterSettings(state);
            const auto cast = world.actorCast(actor, cell);
            const Physics::SweepWorld collision(cast, settings, others);
            try
            {
                state.mPosition = collision.findSpawn(destination);
            }
            catch (const std::runtime_error&)
            {
                return false;
            }
            state.mParent = cell;
            if (yaw)
                state.mRotation.mZ = *yaw;
            state.mInertia = {};
            state.mRecovery = {};
            state.mGrounded = true;
            ++state.mTravelSequence;
            const auto moved = world.put(std::move(state));
            moved->mOnSlope = false;
            world.setAttribute(moved, "Transferred", true, true);
            moved->mNavigationAgent.reset();
            world.mSimulationDirty = true;
            return true;
        }

        int relocateActor(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto actor = checkObject(lua, 2, view);
            const auto destination = Math::readPoint(lua, 3, 1000000);
            const auto cell = lua_isnoneornil(lua, 4) ? actor->mState.mParent : checkObject(lua, 4, view)->mState.mId;
            std::optional<float> yaw;
            if (!lua_isnoneornil(lua, 5))
            {
                yaw = static_cast<float>(checkNumber(lua, 5));
                if (!std::isfinite(*yaw))
                    throw std::invalid_argument("Invalid destination yaw");
            }
            lua_pushboolean(lua, !view.world().mEvaluating && relocate(view, actor, cell, destination, yaw));
            return 1;
        }

        int follow(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto actor = checkObject(lua, 1, view);
            const auto target = checkObject(lua, 2, view);
            if (view.world().mReplication.interacts(actor, target))
                relocate(view, actor, target->mState.mParent, target->mState.mPosition);
            return 0;
        }

        int allowRest(lua_State* lua)
        {
            auto& world = bindings(lua).world();
            lua_pushboolean(lua, world.mRestAction && world.mRestAction(checkString(lua, 1)));
            return 1;
        }

        int requestAutosave(lua_State* lua)
        {
            bindings(lua).world().mAutosaveRequested = true;
            return 0;
        }

        int setAdvancingTime(lua_State* lua)
        {
            bindings(lua).world().mAdvancingTime = checkBoolean(lua, 1);
            return 0;
        }

        int notifyTime(lua_State* lua)
        {
            auto& signal = *static_cast<RuntimeSignal*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto source = checkString(lua, 1);
            const double hours = checkNumber(lua, 2);
            signal.emitArguments([&](lua_State* state) {
                pushString(state, source);
                lua_pushnumber(state, hours);
                return 2;
            });
            return 0;
        }

        int approveTime(lua_State* lua)
        {
            auto& world = bindings(lua).world();
            const auto source = checkString(lua, 1);
            const bool approved = !world.mEvaluating && world.mTimePassage && world.mTimePassage(source);
            if (approved)
                world.mSimulationDirty = true;
            lua_pushboolean(lua, approved);
            return 1;
        }

        int canInteract(lua_State* lua)
        {
            auto& view = bindings(lua);
            lua_pushboolean(lua, view.world().mReplication.interacts(
                checkObject(lua, 1, view), checkObject(lua, 2, view)));
            return 1;
        }

        int occupied(lua_State* lua)
        {
            lua_pushboolean(lua, !bindings(lua).world().mActiveCells.empty());
            return 1;
        }

        int resolvePlacement(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto id = checkString(lua, 2);
            view.push(lua, !world.mEvaluating && world.mResolvePlacement ? world.mResolvePlacement(id) : nullptr);
            return 1;
        }

        int setCellPinned(lua_State* lua)
        {
            auto& world = bindings(lua).world();
            const auto name = checkString(lua, 2);
            const bool pinned = checkBoolean(lua, 3);
            lua_pushboolean(lua, !world.mEvaluating && world.mPinCell && world.mPinCell(name, pinned));
            return 1;
        }

        const World::AnimationKeys& animationFile(lua_State* lua)
        {
            auto& world = bindings(lua).world();
            const std::string path(checkString(lua, 2));
            if (path.empty() || path.size() > 512)
                throw std::invalid_argument("Expected animation path");
            auto [file, inserted] = world.mAnimationKeys.try_emplace(path);
            if (inserted && world.mLoadAnimationKeys)
                file->second = world.mLoadAnimationKeys(path);
            return file->second;
        }

        int getAnimationKeys(lua_State* lua)
        {
            const auto& groups = animationFile(lua).mGroups;
            const std::string group(checkString(lua, 3));
            if (group.empty() || group.size() > 128)
                throw std::invalid_argument("Expected animation group");
            lua_newtable(lua);
            if (auto it = groups.find(group); it != groups.end())
                for (const auto& [name, seconds] : it->second)
                {
                    lua_pushnumber(lua, seconds);
                    lua_setfield(lua, -2, name.c_str());
                }
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int getAnimationEvents(lua_State* lua)
        {
            const auto& events = animationFile(lua).mEvents;
            const auto start = checkNumber(lua, 3);
            const auto stop = checkNumber(lua, 4);
            lua_newtable(lua);
            int index = 0;
            for (const auto& [time, text] : events)
            {
                if (time < start || time > stop)
                    continue;
                lua_newtable(lua);
                lua_pushnumber(lua, time);
                lua_setfield(lua, -2, "Time");
                pushString(lua, text);
                lua_setfield(lua, -2, "Text");
                lua_setreadonly(lua, -1, true);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int sampleAttachment(lua_State* lua)
        {
            const auto& file = animationFile(lua);
            const float time = static_cast<float>(checkNumber(lua, 3));
            const auto model = checkString(lua, 4);
            const auto bone = checkString(lua, 5);
            const auto part = lua_isnoneornil(lua, 6) ? std::string_view{} : checkString(lua, 6);
            const auto socket = lua_isnoneornil(lua, 7) ? std::string_view{} : checkString(lua, 7);
            const float partTime = lua_isnoneornil(lua, 8) ? time : static_cast<float>(checkNumber(lua, 8));
            if (!std::isfinite(time) || !std::isfinite(partTime) || model.empty() || bone.empty() || part.empty() != socket.empty()
                || model.size() > 512 || part.size() > 512 || bone.size() > 256 || socket.size() > 256)
                throw std::invalid_argument("Invalid animation attachment");
            if (file.mSampleAttachment)
            {
                if (auto point = file.mSampleAttachment(time, model, bone, part, socket, partTime))
                {
                    Math::push(lua, Math::vector3(*point));
                    return 1;
                }
            }
            lua_pushnil(lua);
            return 1;
        }

        int getAnimationVelocity(lua_State* lua)
        {
            const auto& file = animationFile(lua);
            const auto bone = checkString(lua, 3);
            const float start = static_cast<float>(checkNumber(lua, 4));
            const float stop = static_cast<float>(checkNumber(lua, 5));
            if (!std::isfinite(start) || !std::isfinite(stop) || stop <= start)
                throw std::invalid_argument("Expected a positive animation interval");
            const float speed = file.mVelocity ? file.mVelocity(bone, start, stop) : 0.f;
            lua_pushnumber(lua, std::isfinite(speed) ? speed : 0.f);
            return 1;
        }

        int getActiveCells(lua_State* lua)
        {
            auto& view = bindings(lua);
            lua_newtable(lua);
            int index = 0;
            for (const auto& id : view.world().mActiveCells)
                if (const auto cell = view.world().find(id))
                {
                    view.push(lua, cell);
                    lua_rawseti(lua, -2, ++index);
                }
            return 1;
        }

        int getActive(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto& world = view.world();
            view.mCellActors.clear();
            lua_newtable(lua);
            int index = 0;
            for (const auto& [id, node] : world.objects())
            {
                const auto& object = node->mState;
                const bool cell = object.mKind == Kind::Cell;
                if (!world.mActiveCells.contains(cell ? id : object.mParent))
                    continue;
                if (!cell && !simulated(object.mKind) && object.mKind != Kind::Actor && object.mKind != Kind::Door
                    && !object.mAttributes.contains("SpawnList"))
                    continue;
                if (object.mKind == Kind::Actor || object.mKind == Kind::NPC || object.mKind == Kind::Creature)
                    view.mCellActors[object.mParent].push_back(node);
                view.push(lua, node);
                lua_rawseti(lua, -2, ++index);
            }
            return 1;
        }

        int leveled(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto& catalog = view.world().mInventorySystem->catalog();
            const auto& lists = catalog.mContents;
            const auto it = lists.find("record:" + std::string(checkString(lua, 1)));
            if (it == lists.end() || !it->second.mLeveled)
                return 0;
            lua_newtable(lua);
            int index = 0;
            for (const auto& entry : it->second.mEntries)
            {
                const auto record = catalog.mRecords.find(entry.mRecord);
                if (record == catalog.mRecords.end())
                    continue;
                lua_newtable(lua);
                pushString(lua, std::string_view(entry.mRecord).substr(7));
                lua_setfield(lua, -2, "Id");
                lua_pushinteger(lua, entry.mLevel);
                lua_setfield(lua, -2, "Level");
                lua_pushboolean(lua, record->second.mKind == Kind::Creature);
                lua_setfield(lua, -2, "Creature");
                lua_rawseti(lua, -2, ++index);
            }
            lua_pushinteger(lua, it->second.mChanceNone);
            lua_pushboolean(lua, it->second.mAllLevels);
            return 3;
        }

        Misc::Vec3f vector(Point p)
        {
            return { p.mX, p.mY, p.mZ };
        }

        int getObjectsInRadius(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto origin = vector(Math::readPoint(lua, 2, 1000000));
            const double radius = checkNumber(lua, 3);
            if (!std::isfinite(radius) || radius < 0)
                throw std::invalid_argument("Expected a finite nonnegative radius");

            // Coordinates can overlap between unrelated spaces. The caller selects the cells.
            luaL_checktype(lua, 4, LUA_TTABLE);
            std::unordered_set<std::string> cells;
            const int count = lua_objlen(lua, 4);
            for (int i = 1; i <= count; ++i)
            {
                lua_rawgeti(lua, 4, i);
                const auto cell = checkObject(lua, -1, view);
                if (cell->mState.mKind != Kind::Cell)
                    throw std::invalid_argument("Expected a list of cells");
                if (view.world().mActiveCells.contains(cell->mState.mId))
                    cells.insert(cell->mState.mId);
                lua_pop(lua, 1);
            }

            lua_newtable(lua);
            int index = 0;
            for (const auto& [id, node] : view.world().objects())
            {
                const auto& state = node->mState;
                if (!cells.contains(state.mParent) || !isA(state.mKind, "WorldObject"))
                    continue;
                if ((vector(state.mPosition) - origin).length2() > radius * radius)
                    continue;
                view.push(lua, node);
                lua_rawseti(lua, -2, ++index);
            }
            return 1;
        }

        template <bool Standing, bool Trigger>
        int getContactActors(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto target = checkObject(lua, 2, view);
            const auto& object = target->mState;
            lua_newtable(lua);
            if (!object.mNetworkId || isA(object.mKind, "Actor") || !world.mActiveCells.contains(object.mParent))
                return 1;

            const Physics::BodyFilter onlyTarget = [&](std::uint32_t body) { return body == object.mNetworkId; };
            int index = 0;
            for (const auto& [id, actor] : world.actors())
            {
                const auto& state = actor->mState;
                if (!sharesSpace(state.mParent, object.mParent) || !world.mActiveCells.contains(state.mParent)
                    || !isSolidActor(state) || !world.mReplication.interacts(actor, target)
                    || (Standing && (!state.mGrounded || actor->mFlying)))
                    continue;
                const auto& cast = world.castFor(state.mParent);
                if (!cast)
                    continue;
                const auto shape = world.characterSettings(state);
                auto center = state.mPosition;
                center.mZ += shape.mHeight / 2;
                Physics::Query query{ center, center, shape.mRadius, shape.mHeight, !Standing, true };
                if constexpr (Standing)
                {
                    // Probe the first visible supporting surface, including the gap left by movement.
                    query.mTo.mZ -= 2 * shape.mGroundOffset + shape.mCollisionMargin;
                    query.mMaxSlope = shape.mMaxSlope;
                    const auto hit = world.actorCast(actor, state.mParent)(query);
                    if (!hit || hit->mBodyId != object.mNetworkId)
                        continue;
                }
                else
                {
                    query.mFilter = &onlyTarget;
                    query.mRadius += shape.mCollisionMargin;
                    query.mHeight += 2 * shape.mCollisionMargin;
                    if constexpr (Trigger)
                    {
                        if (!world.mTriggerOverlap || !world.mTriggerOverlap(object.mParent, query))
                            continue;
                    }
                    else if (!cast(query))
                        continue;
                }
                view.push(lua, actor);
                lua_rawseti(lua, -2, ++index);
            }
            return 1;
        }

        int wanderPoint(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto& state = checkObject(lua, 1, view)->mState;
            const auto home = vector(Math::readPoint(lua, 2, 1000000));
            const float radius = static_cast<float>(checkNumber(lua, 3));
            const float random = static_cast<float>(checkNumber(lua, 4));
            if (!world.mNavigation || !(random >= 0 && random <= 1))
                return 0;
            const auto navigator = world.mNavigation(state.mParent, state.mBounds);
            if (!navigator)
                return 0;
            const auto next = navigator->wanderPoint(home, vector(state.mPosition), radius, random);
            if (!next)
                return 0;
            Math::push(lua, Math::Vector3(next->x(), next->y(), next->z()));
            return 1;
        }

        void placeActor(lua_State* lua, WorldBindings& view, const ObjectPtr& actor)
        {
            auto& world = view.world();
            const auto& state = actor->mState;
            if (!world.mCast || !isSolidActor(state))
                return;
            const auto shape = world.characterSettings(state);
            view.mPlacementRule.push(lua);
            view.push(lua, actor);
            lua_pushnumber(lua, shape.mHeight);
            if (const auto level = swimLevel(world, state, shape.mHeight))
                lua_pushnumber(lua, *level);
            else
                lua_pushnil(lua);
            call(lua, 3, 3);

            auto placed = state;
            if (!lua_isnil(lua, -3))
            {
                const auto cast = world.actorCast(actor, state.mParent);
                const Physics::SweepWorld collision(cast, shape, {});
                const float lift = static_cast<float>(checkNumber(lua, -3));
                const float depth = static_cast<float>(checkNumber(lua, -2));
                const float tolerance = static_cast<float>(checkNumber(lua, -1));
                if (const auto feet = collision.settle(state.mPosition, lift, depth, tolerance))
                {
                    placed.mPosition = *feet;
                    placed.mInertia = {};
                    placed.mRecovery = {};
                    placed.mGrounded = true;
                    actor->mOnSlope = false;
                }
            }
            lua_pop(lua, 3);
            world.put(std::move(placed));
            world.mSimulationDirty = true;
        }

        void placePendingActors(WorldBindings& view)
        {
            auto& world = view.world();
            if (world.mPendingPlacements.empty())
                return;

            runProtected(view.mPlacementRule.state(), [&](lua_State* lua) {
                std::erase_if(world.mPendingPlacements, [&](const std::string& id) {
                    const auto actor = world.find(id);
                    if (!actor || !world.mActiveCells.contains(actor->mState.mParent) || !isSolidActor(actor->mState))
                        return false;
                    placeActor(lua, view, actor);
                    return true;
                });
            });
        }

        void stepActor(WorldBindings& view, const ObjectPtr& object, const Physics::CharacterSettings& settings,
            float dt, const Misc::Vec3f& velocity, float yaw)
        {
            auto& world = view.world();
            const auto& state = object->mState;
            const auto& pos = state.mPosition;
            const auto cast = world.actorCast(object, state.mParent);
            // Resting actors still need to detect a floor moving out from under them.
            // A support sweep avoids collecting every nearby actor for each idle NPC.
            if (velocity.length2() == 0 && yaw == state.mRotation.mZ && state.mGrounded
                && !object->mOnSlope && state.mInertia == Point{}
                && Physics::SweepWorld(cast, settings, {}).supported(pos))
                return;

            Physics::CharacterMotion motion{ .mPosition = { pos.mX, pos.mY, pos.mZ },
                .mInertia = { state.mInertia.mX, state.mInertia.mY, state.mInertia.mZ },
                .mIsOnGround = state.mGrounded, .mIsOnSlope = state.mGrounded && object->mOnSlope };
            motion.mFlying = state.mAttributes.contains("Flying") && state.mAttributes.at("Flying") == Value(true);
            object->mFlying = motion.mFlying;
            motion.mSlowFall = descentScale(state);
            if (const auto level = swimLevel(world, state, settings.mHeight))
                motion.mSwimLevel = *level;

            std::vector<Physics::Occupant> others;
            for (const auto& [cell, actors] : view.mCellActors)
            {
                if (!sharesSpace(state.mParent, cell))
                    continue;
                for (const auto& node : actors)
                {
                    const auto& other = node->mState;
                    if (node == object || !node->mValid || other.mParent != cell || !isSolidActor(other)
                        || !world.mReplication.interacts(object, node))
                        continue;
                    others.push_back({ other.mPosition, other.mBounds });
                }
            }

            const Physics::SweepWorld collision(cast, settings, others);
            auto recovery = state.mRecovery;
            Physics::recoverCharacter(collision, settings, motion, recovery, velocity, state.mRotation.mZ, 0);
            const float startHeight = motion.mPosition.z();
            const bool launched = state.mGrounded && velocity.z() > 0 && !motion.mFlying && startHeight >= motion.mSwimLevel;
            Physics::moveCharacter(collision, settings, motion,
                Physics::characterVelocity(motion, velocity, state.mRotation.mZ, 0), dt);
            object->mOnSlope = motion.mIsOnSlope;
            const bool grounded = motion.mIsOnGround;
            if (launched || !state.mGrounded || !grounded)
                world.mAirborneSteps.push_back({ object, state.mTravelSequence, motion.mPosition.z() - startHeight,
                    dt, state.mGrounded, grounded, launched });
            const Point feet{ motion.mPosition.x(), motion.mPosition.y(), motion.mPosition.z() };
            const Point inertia{ motion.mInertia.x(), motion.mInertia.y(), motion.mInertia.z() };
            world.updateActorMotion(object, feet, yaw, inertia, recovery, grounded);
        }

        int renderTime(lua_State* lua)
        {
            const auto& time = bindings(lua).world().mRenderTime;
            if (!time)
                return 0;
            lua_pushnumber(lua, time->mGameSeconds);
            lua_pushnumber(lua, time->mSimulationSeconds);
            return 2;
        }

        int requestPause(lua_State* lua)
        {
            auto* world = static_cast<World*>(lua_touserdata(lua, lua_upvalueindex(1)));
            if (!world)
            {
                lua_pushnil(lua);
                return 1;
            }
            auto pause = world->mPause.lock();
            if (!pause)
            {
                pause = std::make_shared<World::SimulationPause>();
                world->mPause = pause;
            }
            pushUserdata(lua, pauseType, std::move(pause));
            return 1;
        }

        int releasePause(lua_State* lua)
        {
            static_cast<PauseHandle*>(luaL_checkudata(lua, 1, pauseType))->reset();
            return 0;
        }

        void stepIdleActors(WorldBindings& view, float dt)
        {
            auto& world = view.world();
            if (!world.mCast || !(dt > 0 && dt <= 0.25f))
                return;
            // A missing AI goal must not suspend gravity. Walk and combat already stepped movers.
            for (const auto& [cell, actors] : view.mCellActors)
            {
                if (!world.castFor(cell))
                    continue;
                for (const auto& node : actors)
                {
                    const auto& state = node->mState;
                    if (!node->mValid || state.mParent != cell || state.mKind == Kind::Actor
                        || view.mMovedActors.contains(node) || !isSolidActor(state))
                        continue;
                    if (node->mNavigationAgent)
                        node->mNavigationAgent->mSmoothedVelocity = {};
                    stepActor(view, node, world.characterSettings(state), dt, {}, state.mRotation.mZ);
                }
            }
        }

        int voice(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto& lookup = view.world().mVoice;
            if (!lookup)
                return 0;
            const auto line = lookup(checkObject(lua, 1, view), checkObject(lua, 2, view), checkString(lua, 3),
                luaL_checkinteger(lua, 4));
            const auto& path = line.mPath;
            if ((path.empty() && line.mSubtitle.empty()) || path.size() > 256
                || path.find("..") != std::string::npos || path.find(':') != std::string::npos)
                return 0;
            pushString(lua, path);
            pushString(lua, line.mSubtitle.size() <= 2048 ? line.mSubtitle : std::string{});
            return 2;
        }

        int turnTowards(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto actor = checkObject(lua, 2, view);
            const auto& state = actor->mState;
            const auto goal = Math::readPoint(lua, 3, 1000000);
            const auto dt = static_cast<float>(checkNumber(lua, 4));
            const auto speed = static_cast<float>(checkNumber(lua, 5));
            if ((state.mKind != Kind::NPC && state.mKind != Kind::Creature) || !world.mActiveCells.contains(state.mParent)
                || world.mEvaluating || !(dt > 0 && dt <= 0.25f) || !std::isfinite(speed) || speed < 0)
                return 0;

            const float dx = goal.mX - state.mPosition.mX;
            const float dy = goal.mY - state.mPosition.mY;
            if (dx == 0 && dy == 0)
                return 0;

            const float yaw = state.mRotation.mZ;
            const float angle = static_cast<float>(Misc::normalizeAngle(std::atan2(dx, dy) - yaw));
            const float turn = Navigation::turnDelta(angle, speed, dt, true);
            if (turn != 0)
            {
                world.updateActorMotion(actor, state.mPosition, static_cast<float>(Misc::normalizeAngle(yaw + turn)),
                    state.mInertia, state.mRecovery, state.mGrounded);
            }
            lua_pushnumber(lua, std::abs(angle - turn));
            return 1;
        }

        int moveRelative(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto actor = checkObject(lua, 2, view);
            const auto& state = actor->mState;
            const auto velocity = vector(Math::readPoint(lua, 3, 1000000));
            const auto dt = static_cast<float>(checkNumber(lua, 4));
            if ((state.mKind != Kind::NPC && state.mKind != Kind::Creature) || world.mEvaluating
                || !(dt > 0 && dt <= 0.25f) || !world.mActiveCells.contains(state.mParent)
                || !world.mCast || view.mMovedActors.contains(actor))
                return 0;

            const Point previous = state.mPosition;
            stepActor(view, actor, world.characterSettings(state), dt, velocity, state.mRotation.mZ);
            view.mMovedActors.insert(actor);
            lua_pushboolean(lua, previous != state.mPosition);
            return 1;
        }

        int move(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto object = checkObject(lua, 1, view);
            const auto& current = object->mState;
            const auto goal = vector(Math::readPoint(lua, 2, 1000000));
            const auto dt = static_cast<float>(checkNumber(lua, 3));
            const float speed = static_cast<float>(checkNumber(lua, 4));
            const bool wander = lua_toboolean(lua, 5);
            if (!simulated(current.mKind) || current.mKind == Kind::Container || !(dt > 0 && dt <= 0.25f)
                || !std::isfinite(speed) || speed <= 0 || !world.mActiveCells.contains(current.mParent)
                || !world.mNavigation || !world.castFor(current.mParent))
                return 0;

            const auto navigator = world.mNavigation(current.mParent, current.mBounds);
            if (!navigator)
                return 0;
            // A scripted package can explicitly abandon its cached route, including obstacle history.
            if (!object->mNavigationAgent || (lua_gettop(lua) >= 10 && lua_toboolean(lua, 10)))
                object->mNavigationAgent = std::make_shared<Navigation::Agent>();
            if (!view.mNavigationTiles)
                view.mNavigationTiles = std::make_unique<Navigation::TileQueue>();
            const Navigation::SteeringSettings policy{ current.mBounds.mRadius, static_cast<float>(checkNumber(lua, 6)),
                static_cast<float>(checkNumber(lua, 7)), static_cast<float>(checkNumber(lua, 8)),
                lua_toboolean(lua, 9) != 0 };
            const auto steering = navigator->steer(*object->mNavigationAgent, vector(current.mPosition),
                current.mRotation.mZ, goal, speed, dt, wander, view.mNavigationTiles.get(), policy);
            if (!steering)
                return 0;

            stepActor(view, object, world.characterSettings(current), dt, steering->mVelocity, steering->mYaw);
            view.mMovedActors.insert(object);
            lua_pushboolean(lua, steering->mVelocity.length2() > 0);
            return 1;
        }

        int spawn(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto cell = checkObject(lua, 1, view);
            const auto key = "record:" + std::string(checkString(lua, 2));
            if (world.mEvaluating || cell->mState.mKind != Kind::Cell || !world.mInventorySystem)
                throw std::invalid_argument("Expected a simulation cell");
            const auto& records = world.mInventorySystem->catalog().mRecords;
            const auto it = records.find(key);
            if (it == records.end() || !simulated(it->second.mKind) || key == "record:player")
                throw std::invalid_argument("Expected an actor or container record");
            auto state = it->second;
            state.mParent = cell->mState.mId;
            state.mPosition = Math::readPoint(lua, 3, 1000000);
            const auto clock = world.find("simulation");
            const auto& attrs = clock->mState.mAttributes;
            const auto serial = attrs.contains("Serial") ? std::get<double>(attrs.at("Serial")) + 1 : 1;
            if (!(serial <= 1000000))
                throw std::runtime_error("Spawn ID limit reached");
            world.setAttribute(clock, "Serial", serial, true);
            state.mId = std::to_string(0xff000000u + static_cast<unsigned>(serial));
            state.mNetworkId = static_cast<unsigned>(0xff000000u + serial);
            const auto node = world.mInventorySystem->place(std::move(state));
            if (world.mPendingPlacements.erase(node->mState.mId) && checkBoolean(lua, 4))
                placeActor(lua, view, node);
            world.mSimulationDirty = true;
            view.push(lua, node);
            return 1;
        }

        int destroy(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto node = checkObject(lua, 1, view);
            if (world.mEvaluating || !simulated(node->mState.mKind) || node->mState.mNetworkId < 0xff000000u)
                throw std::invalid_argument("Expected a dynamically spawned object");
            world.mInventorySystem->leave(node->mState.mId);
            world.mReplication.forget(node);
            world.remove(node->mState.mId);
            world.mSimulationDirty = true;
            return 0;
        }

        int reset(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto node = checkObject(lua, 1, view);
            if (world.mEvaluating || !simulated(node->mState.mKind))
                throw std::invalid_argument("Expected an actor or container");
            world.mInventorySystem->leave(node->mState.mId);
            world.mInventorySystem->addActor(node->mState.mId, node->mState.mRecord, false);
            world.mInventoryDirty = true;
            return 0;
        }
    }
}
