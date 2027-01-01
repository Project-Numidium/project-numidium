#include "simulationservices.hpp"

#include "datatypes/math.hpp"
#include "worldbindings.hpp"

#include <components/physics/characterworld.hpp>

#include <charconv>
#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    void pushReference(lua_State* lua, const std::optional<ReferenceSnapshot>& reference)
    {
        if (!reference)
        {
            lua_pushnil(lua);
            return;
        }
        const auto& ref = *reference;
        lua_createtable(lua, 0, 8);
        pushString(lua, ref.mId);
        lua_setfield(lua, -2, "Id");
        pushString(lua, ref.mRecord);
        lua_setfield(lua, -2, "RecordId");
        pushString(lua, ref.mCell);
        lua_setfield(lua, -2, "CellId");
        pushString(lua, ref.mSpace);
        lua_setfield(lua, -2, "SpaceId");
        Math::push(lua, Math::vector3(ref.mPosition));
        lua_setfield(lua, -2, "Position");
        Math::push(lua, Math::vector3(ref.mRotation));
        lua_setfield(lua, -2, "Rotation");
        lua_pushboolean(lua, ref.mDisabled);
        lua_setfield(lua, -2, "Disabled");
        lua_pushboolean(lua, ref.mActive);
        lua_setfield(lua, -2, "Active");
        if (ref.mActorLife)
        {
            lua_pushboolean(lua, ref.mActorLife->mDead);
            lua_setfield(lua, -2, "Dead");
            if (ref.mActorLife->mHealth)
            {
                lua_pushnumber(lua, *ref.mActorLife->mHealth);
                lua_setfield(lua, -2, "Health");
            }
        }
        lua_setreadonly(lua, -1, true);
    }

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            return *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        int resolveReference(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto id = checkString(lua, 2);
            const auto viewer = lua_isnoneornil(lua, 3) ? nullptr : checkObject(lua, 3, view);
            pushReference(lua, view.world().lookupReference(id, viewer));
            return 1;
        }

        int setReferenceEnabled(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto id = checkString(lua, 2);
            const bool enabled = checkBoolean(lua, 3);
            const auto viewer = lua_isnoneornil(lua, 4) ? nullptr : checkObject(lua, 4, view);
            std::uint32_t number = 0;
            const auto [end, error] = std::from_chars(id.data(), id.data() + id.size(), number);
            lua_pushboolean(lua, !world.mEvaluating && world.mSetPlacementEnabled && error == std::errc{}
                    && end == id.data() + id.size() && number && id == std::to_string(number)
                    && world.lookupReference(id, viewer) && world.mSetPlacementEnabled(number, enabled));
            return 1;
        }

        int setActorLife(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto id = checkString(lua, 2);
            ActorLife life{ checkBoolean(lua, 3), checkNumber(lua, 4) };
            if (!lua_isnoneornil(lua, 5))
                life.mRecoverAt = checkNumber(lua, 5);
            const auto viewer = lua_isnoneornil(lua, 6) ? nullptr : checkObject(lua, 6, view);
            std::uint32_t number = 0;
            const auto [end, error] = std::from_chars(id.data(), id.data() + id.size(), number);
            lua_pushboolean(lua, error == std::errc{} && end == id.data() + id.size() && id == std::to_string(number)
                    && view.world().setActorLife(number, life, viewer));
            return 1;
        }

        int hasLinkedPoints(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto& world = view.world();
            const auto object = checkObject(lua, 2, view);
            lua_pushboolean(lua, world.mHasLinkedPathPoints && world.mHasLinkedPathPoints(object->mState));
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

        int releaseAfterSequence(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto target = checkObject(lua, 2, view);
            if (target->mState.mKind != Kind::Activator)
                throw std::invalid_argument("Expected an activator");
            view.world().setAttribute(target, "ReleaseAfterSequence",
                checkBoolean(lua, 3) ? std::optional<Value>(true) : std::nullopt, false);
            return 0;
        }

        int playSequence(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto target = checkObject(lua, 2, view);
            const auto name = checkString(lua, 3);
            const bool restart = !lua_isnoneornil(lua, 4) && checkBoolean(lua, 4);
            lua_pushboolean(lua, world.authority() && !world.mEvaluating && world.mPlaySequence
                && !name.empty() && name.size() <= 128 && world.mPlaySequence(target->mState, name, restart));
            return 1;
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

        template <bool Standing, bool Trigger = false>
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
    }

    void registerSimulationServices(Runtime& runtime, WorldBindings& view, RuntimeSignal& marker)
    {
        runtime.registerService(Role::Server, "ReferenceService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, &view);
            setFunction<resolveReference>(lua, "Resolve", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<setReferenceEnabled>(lua, "SetEnabled", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<setActorLife>(lua, "SetActorLife", 1);
        });
        runtime.registerService(Role::Server, "NavigationService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, &view);
            setFunction<hasLinkedPoints>(lua, "HasLinkedPoints", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<setLinkedPathPoints>(lua, "SetLinkedPathPointsEnabled", 1);
        });
        runtime.registerService(Role::Server, "ContactService", [&](lua_State* lua) {
            lua_pushlightuserdata(lua, &view);
            setFunction<getContactActors<true>>(lua, "GetActorsStandingOn", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getContactActors<false>>(lua, "GetActorsTouching", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getContactActors<false, true>>(lua, "GetActorsInTrigger", 1);
        });
        runtime.registerService(Role::Server, "AnimationService", [&](lua_State* lua) {
            marker.push(lua);
            lua_setfield(lua, -2, "AnimationMarker");
            lua_pushlightuserdata(lua, &view);
            setFunction<releaseAfterSequence>(lua, "SetReleaseAfterSequence", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<playSequence>(lua, "PlaySequence", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getAnimationKeys>(lua, "GetAnimationKeys", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getAnimationEvents>(lua, "GetAnimationEvents", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<getAnimationVelocity>(lua, "GetAnimationVelocity", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<sampleAttachment>(lua, "SampleAttachment", 1);
        });
    }
}
