#ifndef NUMIDIUM_MWRENDER_ACTORANIMATOR_HPP
#define NUMIDIUM_MWRENDER_ACTORANIMATOR_HPP

#include "actorrig.hpp"
#include <components/nif/facegen.hpp>
#include <glm/vec2.hpp>
#include <components/luav2/world.hpp>
#include <components/render/actormotion.hpp>
#include <components/render/hierarchy.hpp>

namespace MWRender::Replica
{
    using Slots = std::map<std::string, std::string>;
    struct Outfit;
    struct Instance
    {
        size_t mNode;
        size_t mAttachment = 0;
        const Nif::Expressions* mExpressions = nullptr;
        bool mPoseOnly = false;
        size_t mRest = Render::NoParent;
        size_t mSocket = Render::NoParent;
        glm::mat4 mOffset{ 1.f };
        std::vector<size_t> mJoints;
    };

    struct Actor
    {
        std::shared_ptr<const Outfit> mOutfit;
        std::weak_ptr<LuaV2::Node> mLifetime;
        std::string mRecord;
        const ActorRig* mRig = nullptr;
        bool mFirstPerson = false;
        bool mPreview = false;
        bool mAttached = false;
        bool mDown = false;
        bool mSwing = false;
        float mRoll = 0;
        float mRadius = 0;
        double mAttackSequence = 0;
        bool mOverlayFinished = false;
        bool mMotionFinished = false;
        float mElapsed = 0;
        double mDistance = 0;
        double mRotation = 0;
        double mForward = 0;
        double mRight = 0;
        Slots mSlots;
        int mWeaponType = -1;
        std::string mOverlay;
        float mRaise = 0;
        float mOverlayTime = 0;
        size_t mRoot = Render::NoParent;
        glm::dvec3 mScale{ 1. };
        LuaV2::Attributes mAppearance;
        Render::ActorMotion mMotion;
        std::vector<glm::mat4> mBlendFrom;
        std::string mAction;
        std::string mIdleMotion;
        double mIdleRequest = -1;
        double mSpeed = 0;
        double mTurn = 0;
        float mBlend = 1;
        bool mDistanceDriven = false;
        std::vector<glm::mat4> mLocal, mWorld;
        std::vector<Instance> mParts;
        float mTime = 0;
        size_t mHead = Render::NoParent;
        glm::vec2 mGaze{};
        std::optional<glm::dvec3> mLookAt;
        std::string mLip, mEmotion;
        Nif::LipTrack mTrack;
        float mIntensity = 0;
        bool mSpeaking = false;
    };

    class ActorAnimator
    {
        Render::Hierarchy& mParent;
        LuaUtil::Binding::RegistryRef mOnKey;
        LuaUtil::Binding::RegistryRef mSelectPose;
        LuaUtil::Binding::RegistryRef mSelectMotion;
        float mBlendSeconds = 0;

    public:
        ActorAnimator(lua_State* lua, Render::Hierarchy& parent, float blendSeconds);
        void pose(lua_State* lua, Actor& actor, const Render::ActorMotion::Step& step, float dt, bool running,
            std::string_view stance, bool blocking, bool sneaking = false, bool grounded = true, double vertical = 0,
            double depth = 0, std::span<const Physics::RigidState> bodies = {});
    };
}

#endif
