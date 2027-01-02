#include "actoranimator.hpp"
#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>

namespace MWRender::Replica
{
    using namespace LuaUtil::Binding;

    ActorAnimator::ActorAnimator(lua_State* lua, Render::Hierarchy& parent, float blendSeconds)
        : mParent(parent)
        , mBlendSeconds(blendSeconds)
    {
        lua_rawgetfield(lua, -1, "SelectPose");
        mSelectPose = RegistryRef(lua, -1);
        lua_pop(lua, 1);
        lua_rawgetfield(lua, -1, "OnKey");
        mOnKey = RegistryRef(lua, -1);
        lua_pop(lua, 1);
        lua_rawgetfield(lua, -1, "SelectMotion");
        if (!lua_isfunction(lua, -1))
            throw std::invalid_argument("Expected an actor motion selector");
        mSelectMotion = RegistryRef(lua, -1);
        lua_pop(lua, 1);
    }

    void ActorAnimator::pose(lua_State* lua, Actor& actor, const Render::ActorMotion::Step& step, float dt,
        bool running, std::string_view stance, bool blocking, bool sneaking, bool grounded, double vertical,
        double depth, std::span<const Physics::RigidState> bodies)
    {
        const auto& rig = *actor.mRig;
        const auto& mBones = rig.mBones;
        const auto& mJoints = rig.mJoints;
        StackGuard guard(lua);
        mSelectPose.push(lua);
        pushString(lua, stance);
        lua_pushboolean(lua, blocking);
        lua_pushinteger(lua, actor.mWeaponType);
        pushString(lua, actor.mOverlay);
        lua_pushboolean(lua, actor.mOverlayFinished);
        rig.mAvailable.push(lua);
        if (actor.mSwing)
            lua_pushnumber(lua, actor.mAttackSequence);
        else
            lua_pushnil(lua);
        lua_pushboolean(lua, actor.mDown);
        call(lua, 8, 4);
        std::string overlay;
        if (!lua_isnil(lua, -4) && rig.mPoses.contains(checkString(lua, -4)))
            overlay = checkString(lua, -4);
        const bool loop = checkBoolean(lua, -3);
        const int priority = checkInteger(lua, -2);
        const bool upper = checkString(lua, -1) == "Upper";
        const bool active = !overlay.empty();
        if (actor.mFirstPerson)
        {
            actor.mRaise = std::clamp(actor.mRaise + (overlay.empty() ? -dt : dt) / mBlendSeconds, 0.f, 1.f);
            if (overlay.empty())
                overlay = actor.mOverlay;
        }
        const bool swing = actor.mSwing && active;
        const bool changed = actor.mOverlay != overlay || swing;
        actor.mSwing = false;
        if (changed)
        {
            actor.mOverlay = overlay;
            actor.mOverlayTime = 0;
            actor.mOverlayFinished = false;
            if (loop || !active || swing)
                actor.mAttached = active;
        }

        // Filter velocity for gait selection only. The stride clock uses real displayed distance.
        const double response = dt > 0 ? 1 - std::exp(-2 * dt / mBlendSeconds) : 0;
        if (step.mReset)
            actor.mSpeed = actor.mTurn = 0;
        else if (dt > 0)
        {
            actor.mSpeed = std::lerp(actor.mSpeed, step.mDistance / dt, response);
            actor.mTurn = std::lerp(actor.mTurn, step.mTurn / dt, response);
        }

        mSelectMotion.push(lua);
        lua_pushnumber(lua, actor.mSpeed);
        lua_pushnumber(lua, actor.mTurn);
        pushString(lua, actor.mAction);
        lua_pushboolean(lua, running);
        lua_pushnumber(lua, actor.mForward);
        lua_pushnumber(lua, actor.mRight);
        lua_pushboolean(lua, sneaking);
        lua_pushboolean(lua, grounded);
        lua_pushnumber(lua, vertical);
        lua_pushnumber(lua, depth);
        lua_pushboolean(lua, actor.mMotionFinished);
        rig.mAvailable.push(lua);
        pushString(lua, stance);
        lua_pushinteger(lua, actor.mWeaponType);
        lua_pushboolean(lua, actor.mFirstPerson);
        if (actor.mMotionFinished && actor.mAction == actor.mIdleMotion)
            actor.mIdleMotion.clear();
        if (!actor.mIdleMotion.empty() && rig.ensureMotion(actor.mIdleMotion))
            pushString(lua, actor.mIdleMotion);
        else
            lua_pushnil(lua);
        lua_pushboolean(lua, actor.mDown);
        call(lua, 17, 6);
        const float roll = lua_isnumber(lua, -1) ? float(lua_tonumber(lua, -1)) : 0.f;
        const float blendSeconds
            = lua_isnumber(lua, -2) ? std::max(0.001f, float(lua_tonumber(lua, -2))) : mBlendSeconds;
        lua_pop(lua, 2);
        const auto& clips = rig.mMotions;
        const auto selected = checkString(lua, -4);
        const std::string_view action = clips.contains(selected) ? selected : std::string_view("Idle");
        const auto& clip = clips.find(action)->second;
        const bool driven = checkBoolean(lua, -3) && clip.mStride > 0;
        const bool cycle = checkBoolean(lua, -2);
        const int motionPriority = lua_isnil(lua, -1) ? 0 : checkInteger(lua, -1);
        const bool newMotion = actor.mAction != action;
        if (step.mReset || changed || newMotion || actor.mRoll != roll)
        {
            const bool transition = !step.mReset && !actor.mAction.empty();
            if (transition)
                actor.mBlendFrom = actor.mLocal;
            actor.mBlend = transition ? 0.f : 1.f;
            // Keep foot phase when changing between distance-driven cycles.
            if (transition && newMotion && driven && actor.mDistanceDriven)
                actor.mTime *= clip.mClip.mDuration / clips.at(actor.mAction).mClip.mDuration;
            else if (step.mReset || newMotion)
                actor.mTime = 0;
            actor.mRoll = roll;
            actor.mAction = action;
            actor.mMotionFinished = false;
        }
        actor.mDistanceDriven = driven;
        const auto duration = clip.mClip.mDuration;
        const double advance = driven ? step.mDistance * duration / (clip.mStride * actor.mScale.y) : dt;
        actor.mMotionFinished = !cycle && actor.mTime + advance >= duration;
        actor.mTime = cycle ? static_cast<float>(std::fmod(actor.mTime + advance, duration))
                            : std::min(float(actor.mTime + advance), std::nextafter(duration, 0.f));
        actor.mBlend = std::min(1.f, actor.mBlend + dt / blendSeconds);

        for (size_t i = 0; i < mJoints.size(); ++i)
            actor.mLocal[i] = mJoints[i].mBind;
        if (!actor.mFirstPerson || motionPriority > 0)
        {
            for (const auto& [name, channel] : clip.mClip.mTracks)
            {
                if (const auto bone = mBones.find(name); bone != mBones.end())
                {
                    auto& local = actor.mLocal[bone->second];
                    local = clip.sample(channel, actor.mTime, local);
                }
            }
        }
        if (!actor.mOverlay.empty())
        {
            const auto& pose = rig.mPoses.at(actor.mOverlay);
            const float next = actor.mOverlayTime + dt;
            if (const auto keys = rig.mKeys.find(actor.mOverlay); !actor.mOverlayFinished && keys != rig.mKeys.end())
            {
                for (const auto& [time, event] : keys->second)
                {
                    if (time < actor.mOverlayTime || time >= next)
                        continue;
                    mOnKey.push(lua);
                    pushString(lua, event);
                    pushString(lua, actor.mOverlay);
                    call(lua, 2, 1);
                    if (lua_isboolean(lua, -1))
                        actor.mAttached = checkBoolean(lua, -1);
                    lua_pop(lua, 1);
                }
            }
            actor.mOverlayFinished = !loop && next >= pose.mDuration;
            actor.mOverlayTime
                = loop ? std::fmod(next, pose.mDuration) : std::min(next, std::nextafter(pose.mDuration, 0.f));
            for (const auto& [name, channel] : pose.mTracks)
            {
                const auto bone = mBones.find(name);
                if (bone == mBones.end() || (upper && !rig.mOverlay[bone->second])
                    || (priority < motionPriority && clip.mClip.mTracks.contains(name)))
                    continue;
                auto& local = actor.mLocal[bone->second];
                local = pose.sample(channel, actor.mOverlayTime, local);
            }
        }
        if (roll != 0 && bodies.empty())
        {
            const auto lift = glm::translate(glm::mat4(1), glm::vec3(0, 0, actor.mRadius * std::abs(std::sin(roll))));
            const auto tilt = glm::rotate(lift, roll, glm::vec3(0, 1, 0));
            for (size_t i = 0; i < mJoints.size(); ++i)
                if (mJoints[i].mParent == Render::NoParent)
                    actor.mLocal[i] = tilt * actor.mLocal[i];
        }
        if (actor.mBlend < 1)
            for (size_t i = 0; i < mJoints.size(); ++i)
                actor.mLocal[i] = Render::blendJoint(actor.mBlendFrom[i], actor.mLocal[i], actor.mBlend);
        // Each Jolt body retains its collision primitive in skeleton bind space.
        // Transform driven joints back into actor space. Unsimulated descendants
        // (fingers, facial bones and equipment sockets) still inherit their parent.
        std::map<size_t, glm::mat4> drivenJoints;
        if (actor.mDown && !bodies.empty())
        {
            const auto inverseRoot = glm::inverse(mParent.mNodes[actor.mRoot].mLocal.value_or(glm::dmat4(1)));
            for (const auto& body : bodies)
            {
                const auto joint = rig.mJointByNode.find(body.mNode);
                if (joint == rig.mJointByNode.end())
                    continue;
                const auto& p = body.mPose.mPosition;
                const auto& q = body.mPose.mRotation;
                auto transform = glm::mat4_cast(glm::dquat(q[3], q[0], q[1], q[2]));
                transform[3] = glm::dvec4(p.mX, p.mY, p.mZ, 1);
                drivenJoints[joint->second] = glm::mat4(inverseRoot * glm::scale(transform, actor.mScale))
                    * rig.mBindWorld[joint->second];
            }
        }
        for (size_t i = 0; i < mJoints.size(); ++i)
        {
            const auto parent = mJoints[i].mParent;
            auto& world = actor.mWorld[i];
            if (const auto joint = drivenJoints.find(i); joint != drivenJoints.end())
            {
                const float weight = step.mReset ? 1.f : 1.f - std::exp(-25.f * dt);
                world = Render::blendJoint(world, joint->second, weight);
                continue;
            }
            world = parent == Render::NoParent ? actor.mLocal[i] : actor.mWorld[parent] * actor.mLocal[i];
            if (i != actor.mHead)
                continue;
            // Apply the offset in actor space about the animated head pivot. Descendant bones
            // and rigid attachments inherit it without feeding the offset back into the clip.
            glm::vec2 angles{};
            if (actor.mLookAt)
            {
                const auto root = mParent.mNodes[actor.mRoot].mLocal;
                const auto target = glm::inverse(root.value_or(glm::dmat4(1))) * glm::dvec4(*actor.mLookAt, 1.);
                const glm::vec3 d = glm::vec3(target) - glm::vec3(world[3]);
                const float range = std::hypot(d.x, d.y);
                if (range > 0.01f)
                {
                    angles.x = std::clamp(std::atan2(-d.x, d.y), -1.15f, 1.15f);
                    angles.y = std::clamp(std::atan2(d.z, range), -0.55f, 0.55f);
                }
            }
            actor.mGaze += (angles - actor.mGaze) * (1.f - std::exp(-9.f * dt));
            const auto pivot = world[3];
            world = glm::rotate(glm::rotate(glm::mat4(1), actor.mGaze.x, glm::vec3(0, 0, 1)),
                actor.mGaze.y, glm::vec3(1, 0, 0)) * world;
            world[3] = pivot;
        }
        for (const auto& part : actor.mParts)
        {
            auto& node = mParent.mNodes[part.mNode];
            if (part.mPoseOnly)
                node.mMask = actor.mAttached ? ~0u : 0u;
            if (const auto& skin = node.mMesh->mSkin)
                skin->palette(node.mDeformation->mPose, [&](size_t i) {
                    return part.mJoints[i] == Render::NoParent ? nullptr : &actor.mWorld[part.mJoints[i]];
                });
            else if (part.mSocket != Render::NoParent)
            {
                const auto joint = !actor.mAttached && part.mRest != Render::NoParent ? part.mRest : part.mSocket;
                node.mLocal = actor.mWorld[joint] * part.mOffset;
            }
        }
    }
}
