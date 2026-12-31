#include "movement.hpp"
#include "sessionrules.hpp"
#include <components/misc/vector.hpp>

#include "call.hpp"
#include "datatypes/math.hpp"
#include "runtime.hpp"
#include "recordcatalog.hpp"
#include "world.hpp"

#include <components/debug/debuglog.hpp>
#include <components/physics/characterworld.hpp>

#include <luav2/movementrules.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        std::optional<Physics::DynamicsSettings> loadDynamics(lua_State* lua, const SessionRules& rules)
        {
            StackGuard guard(lua);
            rules.pushFunction(lua, "Dynamics");
            call(lua, 0, 1);
            if (lua_isnil(lua, -1))
                return {};
            if (!lua_istable(lua, -1))
                throw std::invalid_argument("Expected dynamics settings");
            Physics::DynamicsSettings dynamics;
            const auto number = [&](const char* name, float max) {
                lua_rawgetfield(lua, -1, name);
                const float value = static_cast<float>(checkNumber(lua, -1));
                lua_pop(lua, 1);
                if (!(value >= 0 && value <= max))
                    throw std::invalid_argument(std::string("Invalid dynamics setting ") + name);
                return value;
            };
            dynamics.mGravity = number("Gravity", 1e5f);
            dynamics.mActorRadiusScale = number("ActorRadiusScale", 1);
            dynamics.mMaxPushSpeed = number("MaxPushSpeed", 1e4f);
            lua_rawgetfield(lua, -1, "Settle");
            dynamics.mSettle = checkBoolean(lua, -1);
            lua_pop(lua, 1);
            lua_rawgetfield(lua, -1, "Layers");
            if (!lua_istable(lua, -1))
                throw std::invalid_argument("Expected dynamic layers");
            for (int i = 1; i <= lua_objlen(lua, -1); ++i)
            {
                lua_rawgeti(lua, -1, i);
                const auto layer = checkNumber(lua, -1);
                if (!(layer >= 0 && layer <= 255 && std::floor(layer) == layer))
                    throw std::invalid_argument("Invalid dynamic layer");
                dynamics.mLayers[static_cast<unsigned>(layer)] = true;
                lua_pop(lua, 1);
            }
            return dynamics;
        }
    }

    void MovementService::registerServer(Runtime& runtime, World& world)
    {
        runtime.registerService(Role::Server, "MovementService", [&](lua_State* lua) {
            loadRules(lua, world);
            lua_pushlightuserdata(lua, this);
            setFunction<registerValidator>(lua, "RegisterValidator", 1);
        });
    }

    void MovementService::loadRules(lua_State* lua, World& world)
    {
        mWorld = &world;
        if (const auto* rules = sessionRules(world.mRecords))
        {
            world.mDynamics = loadDynamics(lua, *rules);
            rules->pushFunction(lua, "Movement");
            // The server and prediction both have the resolved content catalog.
            lua_newtable(lua);
            for (const auto& [id, record] : world.mRecords->collection("GameSettings"))
            {
                const auto it = record.mFields.find("Value");
                if (it != record.mFields.end() && std::holds_alternative<double>(it->second))
                {
                    lua_pushnumber(lua, std::get<double>(it->second));
                    lua_setfield(lua, -2, id.c_str());
                }
            }
            lua_setreadonly(lua, -1, true);
            call(lua, 1, 2);
        }
        else
        {
            loadText(lua, sMovementRules, "movement.lua");
            lua_newtable(lua);
            for (const auto& [name, value] : world.mGameSettings)
            {
                if (const auto* number = std::get_if<double>(&value))
                {
                    lua_pushnumber(lua, *number);
                    lua_setfield(lua, -2, name.c_str());
                }
            }
            loadText(lua, sMorrowindMovement, "morrowind/locomotion.lua");
            call(lua, 0, 1);
            call(lua, 2, 2);
        }
        mExteriorLookAhead = 0;
        Physics::CharacterSettings settings;
        if (!lua_isnil(lua, -2))
        {
            const auto read = [&](const char* key, bool optional = false) {
                lua_rawgetfield(lua, -2, key);
                const float value = optional && lua_isnil(lua, -1) ? 0.f : static_cast<float>(checkNumber(lua, -1));
                lua_pop(lua, 1);
                if (!std::isfinite(value) || value < 0)
                    throw std::invalid_argument("Invalid character settings");
                return value;
            };
            mExteriorLookAhead = read("ExteriorLookAhead", true);
            settings.mRadius = read("Radius");
            settings.mHeight = read("Height");
            settings.mStepUp = read("StepUp");
            settings.mStepDown = read("StepDown");
            settings.mMaxSlope = read("MaxSlope");
            settings.mGravity = read("Gravity");
            settings.mEyeHeight = read("EyeHeight", true);
            settings.mSpawnLift = read("SpawnLift", true);
            settings.mSpawnDrop = read("SpawnDrop", true);
            settings.mOccupiedSpawnRadius = read("OccupiedSpawnRadius", true);
            if (settings.mEyeHeight > settings.mHeight || (settings.mSpawnLift > 0 && settings.mSpawnDrop == 0))
                throw std::invalid_argument("Invalid eye height or spawn probe");
            if (const float speed = read("MaxFallSpeed", true); speed > 0)
                settings.mMaxFallSpeed = -speed;
            settings.mUpwardEscape = read("UpwardEscape", true);
            if (settings.mUpwardEscape > settings.mCollisionMargin)
                throw std::invalid_argument("UpwardEscape exceeds the character collision margin");
            if (settings.mRadius <= 0 || settings.mHeight < 2 * settings.mRadius || settings.mMaxSlope >= 90)
                throw std::invalid_argument("Invalid character dimensions or slope");
            lua_rawgetfield(lua, -2, "ExtraSteps");
            settings.mExtraSteps = checkBoolean(lua, -1);
            lua_pop(lua, 1);
        }
        if (world.mActorBounds)
        {
            const auto bounds = world.mActorBounds({ .mKind = Kind::Actor,
                .mBounds = { settings.mRadius, settings.mHeight } }, world.mRecords.get());
            settings.mRadius = bounds.mRadius;
            settings.mHeight = bounds.mHeight;
        }
        world.mCharacterSettings = settings;
        mSimulate = RegistryRef(lua, -1);
        lua_pop(lua, 2);
    }

    void MovementService::registerClient(Runtime& runtime)
    {
        runtime.registerService(Role::Client, "MovementService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, this);
            setFunction<request>(lua, "Request", 1);
        });
    }

    Movement readMovementRequest(lua_State* lua)
    {
        luaL_checktype(lua, 2, LUA_TTABLE);
        const auto axis = [&](const char* name) {
            lua_rawgetfield(lua, 2, name);
            const double value = checkNumber(lua, -1);
            lua_pop(lua, 1);
            if (!(value >= -1 && value <= 1))
                throw std::invalid_argument("Movement axes must be between -1 and 1");
            return static_cast<float>(value);
        };
        const auto flag = [&](const char* name) {
            lua_rawgetfield(lua, 2, name);
            const bool value = checkBoolean(lua, -1);
            lua_pop(lua, 1);
            return value;
        };
        bool hasFacing = false;
        const auto angle = [&](const char* name) {
            lua_rawgetfield(lua, 2, name);
            hasFacing |= !lua_isnil(lua, -1);
            const auto value = lua_isnil(lua, -1) ? 0.f : static_cast<float>(checkNumber(lua, -1));
            lua_pop(lua, 1);
            return value;
        };
        Movement result{ axis("Forward"), axis("Right"), flag("Run"), flag("Sneak"), flag("Jump"), angle("Yaw"),
            angle("Pitch"), hasFacing };
        lua_rawgetfield(lua, 2, "Stance");
        if (!lua_isnil(lua, -1))
        {
            const auto stance = checkString(lua, -1);
            if (stance == "Weapon")
                result.mStance = Stance::Weapon;
            else if (stance == "Spell")
                result.mStance = Stance::Spell;
            else if (stance != "Nothing")
                throw std::invalid_argument("Invalid movement stance");
        }
        lua_pop(lua, 1);
        for (auto [name, value] : { std::pair{ "ThirdPerson", &result.mThirdPerson }, { "Blocking", &result.mBlocking } })
        {
            lua_rawgetfield(lua, 2, name);
            if (!lua_isnil(lua, -1))
                *value = checkBoolean(lua, -1);
            lua_pop(lua, 1);
        }
        if (!result.valid())
            throw std::invalid_argument("Invalid movement angles");
        return result;
    }

    int MovementService::request(lua_State* lua)
    {
        auto& service = *static_cast<MovementService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        const auto input = readMovementRequest(lua);
        const bool accepted = !service.mPending;
        if (accepted)
            service.mPending = input;
        lua_pushboolean(lua, accepted);
        return 1;
    }

    std::optional<Movement> MovementService::takeRequest()
    {
        return std::exchange(mPending, std::nullopt);
    }

    int MovementService::registerValidator(lua_State* lua)
    {
        auto& service = *static_cast<MovementService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        luaL_checktype(lua, 2, LUA_TFUNCTION);
        if (service.mWorld->mEvaluating || service.mValidators.size() >= 64)
            throw std::runtime_error("Cannot register a movement validator");
        service.mValidators.emplace_back(lua, 2);
        return 0;
    }

    namespace
    {
        void pushMovement(lua_State* lua, const Movement& movement)
        {
            lua_createtable(lua, 0, 7);
            lua_pushnumber(lua, movement.mYaw);
            lua_setfield(lua, -2, "Yaw");
            lua_pushnumber(lua, movement.mPitch);
            lua_setfield(lua, -2, "Pitch");
            lua_pushnumber(lua, movement.mForward);
            lua_setfield(lua, -2, "Forward");
            lua_pushnumber(lua, movement.mRight);
            lua_setfield(lua, -2, "Right");
            lua_pushstring(lua, movement.mStance == Stance::Weapon ? "Weapon"
                    : movement.mStance == Stance::Spell ? "Spell" : "Nothing");
            lua_setfield(lua, -2, "Stance");
            lua_pushboolean(lua, movement.mRun);
            lua_setfield(lua, -2, "Run");
            lua_pushboolean(lua, movement.mSneak);
            lua_setfield(lua, -2, "Sneak");
            lua_pushboolean(lua, movement.mJump);
            lua_setfield(lua, -2, "Jump");
            lua_setreadonly(lua, -1, true);
        }
    }

    namespace
    {
        std::vector<Physics::Occupant> occupants(const World& world, const ObjectPtr& actor, std::string_view cell = {})
        {
            if (actor && cell.empty())
                cell = actor->mState.mParent;
            std::vector<Physics::Occupant> result;
            for (const auto& [id, other] : world.actors())
            {
                const auto& state = other->mState;
                if (other == actor || !isSolidActor(state) || (actor && !world.mReplication.interacts(actor, other)))
                    continue;
                if (cell.empty() || sharesSpace(cell, state.mParent))
                    result.push_back({ state.mPosition, state.mBounds });
            }
            return result;
        }

        void pushAttributes(lua_State* lua, const Attributes& attributes)
        {
            for (const auto& [key, value] : attributes)
            {
                if (const auto* number = std::get_if<double>(&value))
                    lua_pushnumber(lua, *number);
                else if (const auto* flag = std::get_if<bool>(&value))
                    lua_pushboolean(lua, *flag);
                else
                    continue;
                lua_setfield(lua, -2, key.c_str());
            }
        }
    }

    float descentScale(const ObjectState& actor)
    {
        const auto it = actor.mAttributes.find("DescentScale");
        if (it != actor.mAttributes.end())
            if (const auto* scale = std::get_if<double>(&it->second))
                return static_cast<float>(std::clamp(*scale, 0.0, 1.0));
        return 1.f;
    }

    std::optional<float> swimLevel(const World& world, const ObjectState& actor, float height)
    {
        if (sessionRules(world.mRecords))
            return {};
        const auto cell = world.find(actor.mParent);
        if (!cell)
            return {};
        const auto& environment = cell->mState.mAttributes;
        const auto water = environment.find("WaterLevel");
        if (water == environment.end() || !std::holds_alternative<double>(water->second))
            return {};

        const auto field = []<class T>(const auto& values, std::string_view key, T fallback) {
            const auto it = values.find(key);
            if (it != values.end())
                if (const auto* value = std::get_if<T>(&it->second))
                    return *value;
            return fallback;
        };
        const float scale = static_cast<float>(field(actor.mAttributes, "Scale", 1.0));
        std::string_view id = actor.mRecord;
        if (id.starts_with("record:"))
            id.remove_prefix(7);
        if (actor.mKind != Kind::Creature)
        {
            const auto* npc = world.mRecords ? world.mRecords->find(id, "NPCs") : nullptr;
            const auto race = field(actor.mAttributes, "Race",
                npc ? field(npc->mFields, "RaceId", std::string{}) : actor.mMorrowind ? actor.mMorrowind->mRace : std::string{});
            const bool female = field(actor.mAttributes, "Female", npc && field(npc->mFields, "IsFemale", false));
            const auto* record = world.mRecords ? world.mRecords->find(race, "Races") : nullptr;
            const bool beast = record && field(record->mFields, "IsBeast", false);
            const double model = field(environment, beast ? "BeastHeight" : "HumanoidHeight", 0.0);
            if (model > 0)
                height = static_cast<float>(model) * scale;
            if (record)
                height *= static_cast<float>(field(record->mFields, female ? "FemaleHeight" : "MaleHeight", 1.0));
        }
        const float ratio = static_cast<float>(field(world.mGameSettings, "fswimheightscale", 0.9));
        return static_cast<float>(std::get<double>(water->second)) - height * ratio;
    }

    Point MovementService::spawn(Point anchor, std::string_view cell, bool tryAnchor, std::string_view actorId) const
    {
        const auto actor = mWorld->find(actorId);
        const auto others = occupants(*mWorld, actor, cell);
        const auto cast = mWorld->actorCast(actor, cell);
        const auto settings = actor ? mWorld->characterSettings(actor->mState) : mWorld->mCharacterSettings;
        const Physics::SweepWorld scene(cast, settings, others);
        if ((!actorId.empty() && !tryAnchor) || settings.mSpawnDrop == 0)
            return scene.findSpawn(anchor, tryAnchor);

        // A fixed start must be safe at the authored point and again at the exact
        // integral feet position that the roster, server and replica will share.
        const auto reject = [&](const char* reason) {
            throw std::runtime_error("Unsafe player start in " + std::string(cell) + ": " + reason);
        };
        if (!cast)
            reject("no collision scene");
        const Physics::SweepWorld terrain(cast, settings, {});
        const float halfHeight = settings.mHeight / 2;
        const auto check = [&](Point feet, bool integral) {
            const Misc::Vec3f from(feet.mX, feet.mY, anchor.mZ + settings.mSpawnLift + halfHeight);
            const Misc::Vec3f to(feet.mX, feet.mY, anchor.mZ - settings.mSpawnDrop + halfHeight);
            const auto floor = terrain.sweep(from, to);
            if (floor.mFraction >= 1 || floor.mActor)
                reject("no support below the marker");
            feet.mZ = floor.mEndPos.z() - halfHeight + settings.mGroundOffset;
            if (integral)
                feet.mZ = std::ceil(feet.mZ);
            const Point center{ feet.mX, feet.mY, feet.mZ + halfHeight };
            if (cast({ center, center, settings.mRadius, settings.mHeight, true, true }))
                reject("standing volume obstructed");
            if (!terrain.supported(feet))
                reject("unwalkable ground");
            return feet;
        };
        const auto occupied = [&](Point feet) {
            return std::ranges::any_of(others, [&](const auto& other) {
                const auto& [base, bounds] = other;
                return base.mZ < feet.mZ + settings.mHeight && feet.mZ < base.mZ + bounds.mHeight
                    && std::hypot(base.mX - feet.mX, base.mY - feet.mY) < settings.mRadius + bounds.mRadius;
            });
        };
        const auto exact = check(anchor, false);
        const auto start = check({ std::round(anchor.mX), std::round(anchor.mY), anchor.mZ }, true);
        if (!occupied(start) && !occupied(exact))
            return start;
        // Travel must land precisely at its destination. Only admission may search
        // nearby and only if the authored start itself is structurally safe.
        if (actorId.empty())
        {
            const Misc::Vec3f from(start.mX, start.mY, start.mZ + halfHeight);
            for (int ring = 1; ring <= 16 && ring * 2 * settings.mRadius <= settings.mOccupiedSpawnRadius; ++ring)
            {
                for (int i = 0; i < 8 * ring; ++i)
                {
                    const float angle = i * std::numbers::pi_v<float> / (4 * ring);
                    const float distance = ring * 2 * settings.mRadius;
                    try
                    {
                        const auto feet = check({ std::round(start.mX + distance * std::cos(angle)),
                                                    std::round(start.mY + distance * std::sin(angle)), anchor.mZ },
                            true);
                        const Misc::Vec3f to(feet.mX, feet.mY, feet.mZ + halfHeight);
                        if (!occupied(feet) && terrain.sweep(from, to).mFraction >= 1)
                            return feet;
                    }
                    catch (const std::runtime_error&)
                    {
                        // Unsupported or obstructed candidate.
                    }
                }
            }
        }
        throw std::runtime_error("Unsafe player start in " + std::string(cell) + ": occupied standing volume");
    }

    std::optional<MovementDelta> MovementService::simulate(
        const Movement& movement, double seconds, Point position, Point inertia, std::string_view actorId,
        Physics::RecoveryState recovery) const
    {
        if (!(seconds > 0 && seconds <= 1) || !movement.valid())
            return {};
        try
        {
            const auto actor = mWorld->find(actorId);
            const auto others = occupants(*mWorld, actor);
            const auto cast = actor ? mWorld->actorCast(actor, actor->mState.mParent)
                : mWorld->mDynamics ? mWorld->actorCast({}, mWorld->mPhysicsCell)
                                    : mWorld->mCast;
            const auto settings = actor ? mWorld->characterSettings(actor->mState) : mWorld->mCharacterSettings;
            const Physics::SweepWorld scene(cast, settings, others);
            Physics::CharacterMotion motion;
            motion.mPosition.set(position.mX, position.mY, position.mZ);
            // Prediction can replay from a corrected pose. Sample its contact instead
            // of borrowing the last replicated actor's slope at a different position.
            const auto contact = cast && inertia.mZ <= 0 ? scene.groundContact(position) : Physics::GroundContact::None;
            motion.mIsOnGround = contact != Physics::GroundContact::None;
            motion.mIsOnSlope = contact == Physics::GroundContact::Steep;
            motion.mInertia.set(inertia.mX, inertia.mY, inertia.mZ);

            Misc::Vec3f local;
            float fatigue = -1;
            runProtected(mSimulate.state(), [&](lua_State* lua) {
                mSimulate.push(lua);
                pushMovement(lua, movement);
                lua_pushnumber(lua, seconds);
                Math::push(lua, Math::vector3(position));
                lua_newtable(lua);
                if (actor)
                {
                    pushAttributes(lua, actor->mState.mAttributes);
                    pushAttributes(lua, actor->mPrivate);
                    // Expose the same replicated slot records to prediction and authority.
                    if (sessionRules(mWorld->mRecords))
                    {
                        lua_newtable(lua);
                        if (const auto equipment = mWorld->find("equipment:" + actor->mState.mId))
                        {
                            for (const auto& [slot, id] : equipment->mState.mSlots)
                            {
                                const auto item = mWorld->record(id);
                                if (!item || !item->mDefinition)
                                    continue;
                                lua_newtable(lua);
                                pushAttributes(lua, item->mDefinition->mFields);
                                lua_setfield(lua, -2, slot.c_str());
                            }
                        }
                        lua_setfield(lua, -2, "Equipment");
                    }
                    if (const auto cell = mWorld->find(actor->mState.mParent))
                        pushAttributes(lua, cell->mState.mAttributes);
                    if (const auto level = swimLevel(*mWorld, actor->mState, settings.mHeight))
                    {
                        lua_pushnumber(lua, *level);
                        lua_setfield(lua, -2, "SwimLevel");
                    }
                }
                lua_pushboolean(lua, motion.mIsOnGround);
                lua_pushboolean(lua, motion.mIsOnSlope);
                // A planar query without collision has no airborne momentum.
                // During prediction use the replayed pose, in local input axes.
                const bool momentum = cast && sessionRules(mWorld->mRecords);
                if (momentum)
                {
                    const float c = std::cos(movement.mYaw);
                    const float s = std::sin(movement.mYaw);
                    lua_pushnumber(lua, c * inertia.mX - s * inertia.mY);
                    lua_pushnumber(lua, s * inertia.mX + c * inertia.mY);
                }
                call(lua, momentum ? 8 : 6, 6);
                local.set(static_cast<float>(checkNumber(lua, -6)), static_cast<float>(checkNumber(lua, -5)),
                    static_cast<float>(checkNumber(lua, -4)));
                motion.mFlying = checkBoolean(lua, -3);
                if (!lua_isnil(lua, -2))
                    motion.mSwimLevel = static_cast<float>(checkNumber(lua, -2));
                if (!lua_isnil(lua, -1))
                    fatigue = static_cast<float>(checkNumber(lua, -1));
            });
            if (!(local.length2() <= 4096.f * 4096.f) || !std::isfinite(fatigue))
                return {};

            const auto start = motion.mPosition;
            const bool launched = motion.mIsOnGround && local.z() > 0 && !motion.mFlying
                && start.z() >= motion.mSwimLevel;
            if (cast)
                Physics::recoverCharacter(scene, settings, motion, recovery, local, movement.mYaw, movement.mPitch);
            const auto velocity = Physics::characterVelocity(motion, local, movement.mYaw, movement.mPitch);
            if (!cast)
                return MovementDelta{ velocity.x() * seconds, velocity.y() * seconds, 0, {}, true, fatigue };

            const float startHeight = motion.mPosition.z();
            if (actor)
                motion.mSlowFall = descentScale(actor->mState);
            Physics::moveCharacter(scene, settings, motion, velocity, static_cast<float>(seconds));
            const auto displacement = motion.mPosition - start;
            if (!std::isfinite(displacement.length2()) || !(motion.mInertia.length2() <= 4096.f * 4096.f))
                return {};
            return MovementDelta{ displacement.x(), displacement.y(), displacement.z(),
                { motion.mInertia.x(), motion.mInertia.y(), motion.mInertia.z() },
                motion.mIsOnGround, fatigue, motion.mFlying, recovery,
                motion.mPosition.z() - startHeight, launched };
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "Character movement failed: " << error.what();
            return {};
        }
    }

    bool Movement::valid() const
    {
        return mStance <= Stance::Spell && std::abs(mForward) <= 1 && std::abs(mRight) <= 1
            && std::abs(mYaw) <= std::numbers::pi_v<float> && std::abs(mPitch) <= std::numbers::pi_v<float> / 2;
    }

    bool MovementService::allows(std::string_view character, const Movement& movement) const
    {
        if (!mWorld || mWorld->mEvaluating || !movement.valid())
            return false;
        const auto player = mWorld->playerFor(character);
        if (!player || !mWorld->find(player->mState.mActor))
            return false;
        if (mValidators.empty())
            return true;

        WorldEvaluation evaluation(*mWorld);
        for (const auto& validator : mValidators)
        {
            bool accepted = false;
            try
            {
                runProtected(validator.state(), [&](lua_State* lua) {
                    validator.push(lua);
                    pushString(lua, player->mState.mActor);
                    pushMovement(lua, movement);
                    call(lua, 2, 1);
                    accepted = checkBoolean(lua, -1);
                });
            }
            catch (const std::exception& error)
            {
                Log(Debug::Error) << "SERVER rejected movement: " << error.what();
            }
            if (!accepted)
                return false;
        }
        return true;
    }
}
