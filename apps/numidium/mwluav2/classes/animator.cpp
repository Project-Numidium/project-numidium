#include "animator.hpp"
#include <components/luav2/worldbindings.hpp>
#include <map>
#include "../actorpresentation.hpp"
#include "../../mwmechanics/weapontype.hpp"
#include "../../mwrender/animation.hpp"
#include "../../mwrender/weaponanimation.hpp"
#include <components/luav2/datatypes/math.hpp>
#include "../../mwworld/class.hpp"
#include "../../mwworld/inventorystore.hpp"

#include <components/esm3/loadweap.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/lower.hpp>

#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr char posesKey[] = "Numidium.Animation.FacePoses";
        using Poses = std::map<std::weak_ptr<Node>, FacePose, std::owner_less<>>;

        int getSequenceEvents(lua_State* lua)
        {
            lua_rawgetfield(lua, LUA_REGISTRYINDEX, "Numidium.Animation.Sequences");
            if (!lua_istable(lua, -1))
                return 0;
            lua_pushvalue(lua, 2);
            lua_rawget(lua, -2);
            if (!lua_istable(lua, -1))
                return 0;
            lua_pushvalue(lua, 3);
            lua_rawget(lua, -2);
            return 1;
        }

        int setFacePose(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            auto& poses = *static_cast<Poses*>(lua_touserdata(lua, lua_upvalueindex(2)));
            const auto actor = checkObject(lua, 2, view);
            std::erase_if(poses, [](const auto& pair) { return pair.first.expired(); });
            if (lua_isnoneornil(lua, 3) && lua_isnoneornil(lua, 4) && lua_isnoneornil(lua, 6))
            {
                poses.erase(actor);
                return 0;
            }
            FacePose pose;
            if (!lua_isnoneornil(lua, 3))
            {
                const auto p = Math::readPoint(lua, 3);
                if (!std::isfinite(p.mX) || !std::isfinite(p.mY) || !std::isfinite(p.mZ))
                    throw std::invalid_argument("Expected a finite gaze target");
                pose.mTarget.emplace(p.mX, p.mY, p.mZ);
            }
            if (!lua_isnoneornil(lua, 4))
            {
                pose.mLip = checkString(lua, 4);
                pose.mSeconds = static_cast<float>(checkNumber(lua, 5));
                if (!pose.mLip.ends_with(".lip") || pose.mLip.find("..") != std::string::npos
                    || !std::isfinite(pose.mSeconds) || pose.mSeconds < 0)
                    throw std::invalid_argument("Expected a lip track and playback time");
            }
            if (!lua_isnoneornil(lua, 6))
            {
                pose.mExpression = checkString(lua, 6);
                pose.mStrength = static_cast<float>(checkNumber(lua, 7));
                if (!(pose.mStrength >= 0 && pose.mStrength <= 1))
                    throw std::invalid_argument("Expected a normalized expression strength");
            }
            poses[actor] = std::move(pose);
            return 0;
        }

        constexpr char animatorType[] = "Numidium.Animator";
        constexpr char trackType[] = "Numidium.AnimationTrack";

        struct Animator
        {
            ActorPresentation* mPresentation;
            std::weak_ptr<PresentedActor> mActor;
        };

        struct Track
        {
            ActorPresentation* mPresentation;
            std::shared_ptr<AnimationTrack> mTrack;
        };

        int getAnimators(lua_State* lua);
        int readAnimator(lua_State* lua);
        int writeAnimator(lua_State* lua);
        int hasAnimation(lua_State* lua);
        int playEffect(lua_State* lua);
        int stopEffect(lua_State* lua);
        int loadAnimation(lua_State* lua);
        int lookAt(lua_State* lua);
        int setEquipmentAnimation(lua_State* lua);
        int setAimPose(lua_State* lua);
        int setBlendPriority(lua_State* lua);
        int getKeyTime(lua_State* lua);
        int readTrack(lua_State* lua);
        int writeTrack(lua_State* lua);
        int play(lua_State* lua);
        int stop(lua_State* lua);
    }

    void registerReplicaAnimation(lua_State* lua, WorldBindings& view)
    {
        lua_pushlightuserdata(lua, &view);
        auto* storage = lua_newuserdatadtor(lua, sizeof(Poses),
            [](lua_State*, void* value) { std::destroy_at(static_cast<Poses*>(value)); });
        std::construct_at(static_cast<Poses*>(storage));
        lua_pushvalue(lua, -1);
        lua_rawsetfield(lua, LUA_REGISTRYINDEX, posesKey);
        setFunction<setFacePose>(lua, "SetFacePose", 2);
        setFunction<getSequenceEvents>(lua, "GetSequenceEvents");
    }

    const FacePose* facePose(lua_State* lua, const ObjectPtr& actor)
    {
        lua_rawgetfield(lua, LUA_REGISTRYINDEX, posesKey);
        const auto* poses = static_cast<const Poses*>(lua_touserdata(lua, -1));
        lua_pop(lua, 1);
        if (poses)
            if (const auto it = poses->find(actor); it != poses->end())
                return &it->second;
        return nullptr;
    }

    void registerAnimationService(Runtime& runtime, ActorPresentation& presentation)
    {
        runtime.registerService(Role::Client, "AnimationService", [&](lua_State* lua) {
            if (luaL_newmetatable(lua, animatorType))
            {
                setFunction<readAnimator>(lua, "__index");
                setFunction<writeAnimator>(lua, "__newindex");
                lua_pushboolean(lua, false);
                lua_setfield(lua, -2, "__metatable");
                lua_setreadonly(lua, -1, true);
            }
            lua_pop(lua, 1);
            if (luaL_newmetatable(lua, trackType))
            {
                setFunction<readTrack>(lua, "__index");
                setFunction<writeTrack>(lua, "__newindex");
                lua_pushboolean(lua, false);
                lua_setfield(lua, -2, "__metatable");
                lua_setreadonly(lua, -1, true);
            }
            lua_pop(lua, 1);
            lua_newtable(lua);
            lua_pushinteger(lua, MWRender::BlendMask_LowerBody);
            lua_setfield(lua, -2, "LowerBody");
            lua_pushinteger(lua, MWRender::BlendMask_Torso);
            lua_setfield(lua, -2, "Torso");
            lua_pushinteger(lua, MWRender::BlendMask_LeftArm);
            lua_setfield(lua, -2, "LeftArm");
            lua_pushinteger(lua, MWRender::BlendMask_RightArm);
            lua_setfield(lua, -2, "RightArm");
            lua_pushinteger(lua, MWRender::BlendMask_UpperBody);
            lua_setfield(lua, -2, "UpperBody");
            lua_pushinteger(lua, MWRender::BlendMask_All);
            lua_setfield(lua, -2, "All");
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "BlendMask");

            lua_pushlightuserdata(lua, &presentation);
            setFunction<getAnimators>(lua, "GetAnimators", 1);
        });
    }

    void ActorPresentation::pushAnimator(lua_State* lua, const ObjectPtr& actor)
    {
        const auto it = mActors.find(actor->mState.mId);
        if (it == mActors.end() || it->second->mNode != actor)
        {
            lua_pushnil(lua);
            return;
        }
        auto& ref = it->second->mHandle;
        if (ref)
            ref.push(lua);
        else
        {
            pushUserdata(lua, animatorType, Animator{ this, it->second });
            ref = RegistryRef(lua, -1);
        }
    }

    void ActorPresentation::pushAnimators(lua_State* lua)
    {
        lua_createtable(lua, static_cast<int>(mActors.size()), 0);
        int index = 0;
        for (const auto& [id, actor] : mActors)
        {
            if (!actor->mNode->mValid)
                continue;
            pushAnimator(lua, actor->mNode);
            lua_rawseti(lua, -2, ++index);
        }
    }

    MWWorld::Ptr getPresentedActor(lua_State* lua, int index)
    {
        if (lua_isnoneornil(lua, index))
            return {};
        // An invalid object rejects access to Animator.
        lua_getfield(lua, index, "IsValid");
        const bool valid = lua_toboolean(lua, -1);
        lua_pop(lua, 1);
        if (!valid)
            return {};

        lua_getfield(lua, index, "Animator");
        const auto* handle = static_cast<Animator*>(testUserdata(lua, -1, animatorType));
        const auto actor = handle ? handle->mActor.lock() : nullptr;
        lua_pop(lua, 1);
        return actor && actor->mNode->mValid ? actor->mPtr : MWWorld::Ptr();
    }

    namespace
    {
        int getAnimators(lua_State* lua)
        {
            static_cast<ActorPresentation*>(lua_touserdata(lua, lua_upvalueindex(1)))->pushAnimators(lua);
            return 1;
        }

        Animator& animator(lua_State* lua)
        {
            return *static_cast<Animator*>(luaL_checkudata(lua, 1, animatorType));
        }

        PresentedActor& requireActor(const std::weak_ptr<PresentedActor>& owner)
        {
            auto actor = owner.lock();
            if (!actor || !actor->mNode->mValid)
                throw std::runtime_error("Actor is no longer presented");
            return *actor;
        }

        const ESM::WeaponType* equipment(const PresentedActor& actor)
        {
            if (actor.mStance == "Spell")
                return MWMechanics::getWeaponType(ESM::WeaponType::Spell);
            if (!actor.mPtr.getClass().hasInventoryStore(actor.mPtr))
                return nullptr;
            auto& store = actor.mPtr.getClass().getInventoryStore(actor.mPtr);
            const auto right = store.getSlot(MWWorld::InventoryStore::Slot_CarriedRight);
            if (right == store.end())
                return MWMechanics::getWeaponType(ESM::WeaponType::HandToHand);
            if (right->getType() == ESM::Weapon::sRecordId)
                return MWMechanics::getWeaponType(right->get<ESM::Weapon>()->mBase->mData.mType);
            return MWMechanics::getWeaponType(ESM::WeaponType::PickProbe);
        }

        int readAnimator(lua_State* lua)
        {
            const auto& handle = animator(lua);
            const auto key = checkString(lua, 2);
            if (key == "IsValid")
            {
                const auto actor = handle.mActor.lock();
                lua_pushboolean(lua, actor && actor->mNode->mValid);
                return 1;
            }
            auto& actor = requireActor(handle.mActor);
            if (key == "Actor")
                handle.mPresentation->bindings().push(lua, actor.mNode);
            else if (key == "LoadAnimation")
                pushFunction<loadAnimation>(lua);
            else if (key == "HasAnimation")
                pushFunction<hasAnimation>(lua);
            else if (key == "PlayEffect")
                pushFunction<playEffect>(lua);
            else if (key == "StopEffect")
                pushFunction<stopEffect>(lua);
            else if (key == "LookAt")
                pushFunction<lookAt>(lua);
            else if (key == "LookTarget")
                handle.mPresentation->bindings().push(lua, handle.mPresentation->bindings().world().find(actor.mGaze));
            else if (key == "AutoLook")
                lua_pushboolean(lua, actor.mAutomatic);
            else if (key == "SetEquipmentAnimation")
                pushFunction<setEquipmentAnimation>(lua);
            else if (key == "SetAimPose")
                pushFunction<setAimPose>(lua);
            else if (key == "Position")
                return Math::push(lua, Math::Vector3(actor.mPosition.x(), actor.mPosition.y(), actor.mPosition.z()));
            else if (key == "IsBipedal")
                lua_pushboolean(lua, actor.mPtr.getClass().isBipedal(actor.mPtr));
            else if (key == "ShowEquipment")
                lua_pushboolean(lua, actor.mShowEquipment);
            else if (key == "ShowAmmunition")
                lua_pushboolean(lua, actor.mShowAmmunition);
            else if (key == "AmmunitionPosition" || key == "WeaponPosition")
            {
                if (auto* model = dynamic_cast<MWRender::WeaponAnimation*>(actor.mAnimation))
                    if (auto point = model->attachmentPosition(key == "AmmunitionPosition"))
                        return Math::push(lua, Math::Vector3(point->x(), point->y(), point->z()));
                lua_pushnil(lua);
            }
            else if (key == "ShowOffhand")
            {
                if (actor.mShowOffhand)
                    lua_pushboolean(lua, *actor.mShowOffhand);
                else
                    lua_pushnil(lua);
            }
            else if (key == "IsLocal")
                lua_pushboolean(lua, actor.mLocal);
            else if (key == "FirstPerson")
                lua_pushboolean(lua, actor.mFirstPerson);
            else if (key == "Grounded")
                lua_pushboolean(lua, actor.mGrounded);
            else if (key == "Swimming")
                lua_pushboolean(lua, actor.mSwimming);
            else if (key == "Running")
                lua_pushboolean(lua, actor.mRunning);
            else if (key == "Sneaking")
                lua_pushboolean(lua, actor.mSneaking);
            else if (key == "Stance")
                pushString(lua, actor.mStance);
            else if (key == "EquipmentTwoHanded")
            {
                const auto* type = equipment(actor);
                lua_pushboolean(lua, type && (type->mFlags & ESM::WeaponType::TwoHanded));
            }
            else if (key == "EquipmentSuffix" || key == "EquipmentGroup")
            {
                const auto* type = equipment(actor);
                if (type)
                    pushString(lua, Misc::StringUtils::lowerCase(
                        key == "EquipmentSuffix" ? type->mShortGroup : type->mLongGroup));
                else
                    lua_pushliteral(lua, "");
            }
            else if (key == "BaseAnimation")
                pushString(lua, actor.mAnimation->getActiveGroup(MWRender::BoneGroup_LowerBody));
            else if (key == "UpperAnimation")
                pushString(lua, actor.mAnimation->getActiveGroup(MWRender::BoneGroup_Torso));
            else if (key == "HeadYaw")
                lua_pushnumber(lua, actor.mAnimation->getHeadYaw());
            else if (key == "HeadPitch")
                lua_pushnumber(lua, actor.mAnimation->getHeadPitch());
            else if (key == "Speed")
                lua_pushnumber(lua, actor.mSpeed);
            else if (key == "Forward")
                lua_pushnumber(lua, actor.mForward);
            else if (key == "Right")
                lua_pushnumber(lua, actor.mRight);
            else if (key == "TurnSpeed")
                lua_pushnumber(lua, actor.mTurn);
            else if (key == "SimulationTime")
                lua_pushnumber(lua, handle.mPresentation->clock());
            else
                lua_pushnil(lua);
            return 1;
        }

        int writeAnimator(lua_State* lua)
        {
            auto& actor = requireActor(animator(lua).mActor);
            const auto key = checkString(lua, 2);
            if (key == "AutoLook")
            {
                actor.mAutomatic = checkBoolean(lua, 3);
                actor.mScanDelay = 0;
            }
            else if (key == "ShowEquipment")
                actor.mShowEquipment = checkBoolean(lua, 3);
            else if (key == "ShowAmmunition")
            {
                // The legacy attach operation also draws thrown weapons and plays their sound.
                const auto* type = checkBoolean(lua, 3) ? equipment(actor) : nullptr;
                actor.mShowAmmunition = type && type->mWeaponClass == ESM::WeaponType::Ranged;
            }
            else if (key == "ShowOffhand")
            {
                if (lua_isnil(lua, 3))
                    actor.mShowOffhand.reset();
                else
                    actor.mShowOffhand = checkBoolean(lua, 3);
            }
            else
                throw std::runtime_error("Unknown or read-only Animator property");
            return 0;
        }

        int lookAt(lua_State* lua)
        {
            const auto& handle = animator(lua);
            auto& actor = requireActor(handle.mActor);
            if (lua_isnoneornil(lua, 2))
                actor.mLookTarget.clear();
            else
            {
                const auto target = checkObject(lua, 2, handle.mPresentation->bindings());
                if (!isA(target->mState.mKind, "Actor") || target == actor.mNode)
                    throw std::runtime_error("Expected another actor");
                actor.mLookTarget = target->mState.mId;
            }
            actor.mScanDelay = 0;
            return 0;
        }

        int setAimPose(lua_State* lua)
        {
            auto& actor = requireActor(animator(lua).mActor);
            const auto weight = checkNumber(lua, 2);
            const auto precise = checkBoolean(lua, 3);
            if (!(weight >= 0 && weight <= 1))
                throw std::runtime_error("Expected pitch weight between 0 and 1");
            actor.mAnimation->setPitchFactor(static_cast<float>(weight));
            actor.mAnimation->setAccurateAiming(precise);
            return 0;
        }

        int setEquipmentAnimation(lua_State* lua)
        {
            auto& actor = requireActor(animator(lua).mActor);
            const std::string group(checkString(lua, 2));
            if (!group.empty() && !actor.mAnimation->hasAnimation(group))
                throw std::runtime_error("Unknown equipment animation group");
            actor.mAnimation->setWeaponGroup(group, checkBoolean(lua, 3));
            return 0;
        }

        int hasAnimation(lua_State* lua)
        {
            auto& actor = requireActor(animator(lua).mActor);
            lua_pushboolean(lua, actor.mAnimation->hasAnimation(checkString(lua, 2)));
            return 1;
        }

        std::string loopId(lua_State* lua, int index)
        {
            const auto key = checkString(lua, index);
            if (key.empty())
                throw std::invalid_argument("Expected a non-empty effect key");
            return "luau/" + std::string(key);
        }

        int playEffect(lua_State* lua)
        {
            auto& animation = *requireActor(animator(lua).mActor).mAnimation;
            auto model = VFS::Path::toNormalized(checkString(lua, 2));
            const auto bone = lua_isnoneornil(lua, 3) ? std::string_view{} : checkString(lua, 3);
            const auto texture = lua_isnoneornil(lua, 4) ? std::string_view{} : checkString(lua, 4);
            const auto id = lua_isnoneornil(lua, 5) ? std::string{} : loopId(lua, 5);
            if (model.value().empty() || (!bone.empty() && !animation.hasNode(bone)))
            {
                lua_pushboolean(lua, false);
                return 1;
            }

            if (!model.value().starts_with("meshes/"))
                model = Misc::ResourceHelpers::correctMeshPath(model);
            animation.addEffect(model.value(), id, !id.empty(), bone, texture);
            lua_pushboolean(lua, true);
            return 1;
        }

        int stopEffect(lua_State* lua)
        {
            auto& animation = *requireActor(animator(lua).mActor).mAnimation;
            animation.removeEffect(loopId(lua, 2));
            return 0;
        }

        int loadAnimation(lua_State* lua)
        {
            const auto& handle = animator(lua);
            auto& actor = requireActor(handle.mActor);
            const auto name = checkString(lua, 2);
            if (name.empty() || !actor.mAnimation->hasAnimation(name))
                throw std::runtime_error("Unknown animation group");
            auto track = std::make_shared<AnimationTrack>();
            track->mOwner = handle.mActor;
            track->mName = name;
            pushUserdata(lua, trackType, Track{ handle.mPresentation, std::move(track) });
            return 1;
        }

        Track& playback(lua_State* lua)
        {
            return *static_cast<Track*>(luaL_checkudata(lua, 1, trackType));
        }

        int checkBlendMask(lua_State* lua, int index)
        {
            const int mask = checkInteger(lua, index);
            if (mask < 1 || mask > MWRender::BlendMask_All)
                throw std::runtime_error("Invalid animation blend mask");
            return mask;
        }

        int setBlendPriority(lua_State* lua)
        {
            auto& track = *playback(lua).mTrack;
            requireActor(track.mOwner);
            if (track.mPlaying)
                throw std::runtime_error("Stop the track before changing its playback settings");
            const int mask = checkBlendMask(lua, 2);
            const int priority = checkInteger<unsigned char>(lua, 3);
            for (int i = 0; i < MWRender::Num_BoneGroups; ++i)
                if (mask & (1 << i))
                    track.mBlendPriority[static_cast<MWRender::BoneGroup>(i)] = priority;
            return 0;
        }

        int getKeyTime(lua_State* lua)
        {
            const auto& track = *playback(lua).mTrack;
            const auto& animation = *requireActor(track.mOwner).mAnimation;
            const auto prefix = track.mName + ": ";
            const float start = animation.getTextKeyTime(prefix + track.mStart);
            const float time = animation.getTextKeyTime(prefix + std::string(checkString(lua, 2)));
            if (start < 0 || time < 0)
                lua_pushnil(lua);
            else
                lua_pushnumber(lua, time - start);
            return 1;
        }

        int readTrack(lua_State* lua)
        {
            const auto& handle = playback(lua);
            auto& track = *handle.mTrack;
            const auto key = checkString(lua, 2);
            if (key == "IsPlaying")
            {
                lua_pushboolean(lua, !track.mOwner.expired() && track.mPlaying);
                return 1;
            }
            const auto& actor = requireActor(track.mOwner);
            if (key == "Play")
                pushFunction<play>(lua);
            else if (key == "Stop")
                pushFunction<stop>(lua);
            else if (key == "Name")
                pushString(lua, track.mName);
            else if (key == "Speed")
                lua_pushnumber(lua, track.mSpeed);
            else if (key == "Progress")
                lua_pushnumber(lua, track.mProgress);
            else if (key == "SetBlendPriority")
                pushFunction<setBlendPriority>(lua);
            else if (key == "GetKeyTime")
                pushFunction<getKeyTime>(lua);
            else if (key == "LoopCount")
            {
                if (track.mLoopCount)
                    lua_pushnumber(lua, *track.mLoopCount);
                else
                    lua_pushnil(lua);
            }
            else if (key == "Velocity")
                lua_pushnumber(lua, actor.mAnimation->getVelocity(track.mName));
            else if (key == "Looped")
                lua_pushboolean(lua, track.mLooped);
            else if (key == "HoldLastFrame")
                lua_pushboolean(lua, track.mHold);
            else if (key == "Priority")
                lua_pushinteger(lua, track.mPriority);
            else if (key == "BlendMask")
                lua_pushinteger(lua, track.mMask);
            else if (key == "StartKey" || key == "StopKey")
                pushString(lua, key == "StartKey" ? track.mStart : track.mStop);
            else if (key == "Length")
            {
                auto& animation = *actor.mAnimation;
                const float start = animation.getTextKeyTime(track.mName + ": " + track.mStart);
                const float end = animation.getTextKeyTime(track.mName + ": " + track.mStop);
                lua_pushnumber(lua, start >= 0 ? std::max(0.f, end - start) : 0);
            }
            else if (key == "KeyReached" || key == "Stopped")
            {
                auto& signal = key == "KeyReached" ? track.mKeyReached : track.mStopped;
                if (!signal)
                {
                    signal = &handle.mPresentation->signal();
                    requireActor(track.mOwner).mSignals.push_back(signal);
                }
                signal->push(lua);
            }
            else
                lua_pushnil(lua);
            return 1;
        }

        int writeTrack(lua_State* lua)
        {
            auto& track = *playback(lua).mTrack;
            requireActor(track.mOwner);
            const auto key = checkString(lua, 2);
            if (key == "Speed")
            {
                const auto value = checkNumber(lua, 3);
                if (!(value >= 0 && value <= 100))
                    throw std::runtime_error("Expected animation speed between 0 and 100");
                track.mSpeed = static_cast<float>(value);
            }
            else if (key == "Looped")
            {
                const bool loop = checkBoolean(lua, 3);
                if (track.mLooped != loop && track.mPlaying)
                    track.mRestart = true;
                track.mLooped = loop;
            }
            else if (track.mPlaying)
                throw std::runtime_error("Stop the track before changing its playback settings");
            else if (key == "HoldLastFrame")
                track.mHold = checkBoolean(lua, 3);
            else if (key == "Priority")
            {
                track.mPriority = checkInteger<unsigned char>(lua, 3);
                track.mBlendPriority = MWRender::AnimPriority(track.mPriority);
            }
            else if (key == "LoopCount")
            {
                if (lua_isnil(lua, 3))
                    track.mLoopCount.reset();
                else
                    track.mLoopCount = checkInteger<unsigned>(lua, 3);
            }
            else if (key == "BlendMask")
                track.mMask = checkBlendMask(lua, 3);
            else if (key == "StartKey" || key == "StopKey")
                (key == "StartKey" ? track.mStart : track.mStop) = checkString(lua, 3);
            else
                throw std::runtime_error("Unknown or read-only AnimationTrack property");
            return 0;
        }

        int play(lua_State* lua)
        {
            const auto& handle = playback(lua);
            requireActor(handle.mTrack->mOwner);
            const auto start = lua_isnoneornil(lua, 2) ? 0.0 : checkNumber(lua, 2);
            if (!(start >= 0 && start <= 1))
                throw std::runtime_error("Expected animation progress between 0 and 1");
            handle.mTrack->mProgress = static_cast<float>(start);
            handle.mPresentation->play(handle.mTrack);
            return 0;
        }

        int stop(lua_State* lua)
        {
            const auto& handle = playback(lua);
            if (!handle.mTrack->mOwner.expired())
                handle.mPresentation->stop(*handle.mTrack);
            return 0;
        }
    }
}
