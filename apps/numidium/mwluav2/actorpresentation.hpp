#ifndef NUMIDIUM_MWLUAV2_ACTORPRESENTATION_HPP
#define NUMIDIUM_MWLUAV2_ACTORPRESENTATION_HPP

#include <components/misc/vector.hpp>
#include <optional>

#include "../mwrender/animationpriority.hpp"
#include "../mwworld/ptr.hpp"

#include <components/luav2/movementtypes.hpp>
#include <components/luav2/worldbindings.hpp>

namespace MWRender
{
    class Animation;
}

namespace LuaV2
{
    struct PresentedActor;

    struct AnimationTrack
    {
        std::weak_ptr<PresentedActor> mOwner;
        std::string mName;
        std::string mStart = "start";
        std::string mStop = "stop";
        float mSpeed = 1;
        float mProgress = 0;
        int mPriority = 10;
        MWRender::AnimPriority mBlendPriority{ 10 };
        std::optional<unsigned> mLoopCount;
        int mMask = 15;
        bool mLooped = false;
        bool mPlaying = false;
        bool mHold = false;
        bool mRestart = false;
        RuntimeSignal* mKeyReached = nullptr;
        RuntimeSignal* mStopped = nullptr;
    };

    struct PresentedActor
    {
        ObjectPtr mNode;
        MWWorld::Ptr mPtr;
        LuaUtil::Binding::RegistryRef mHandle;
        MWRender::Animation* mAnimation = nullptr;
        std::map<int, std::shared_ptr<AnimationTrack>> mLayers;
        std::vector<std::string> mDisabled;
        std::vector<RuntimeSignal*> mSignals;
        std::string mLookTarget;
        std::string mGaze;
        std::string mStance;
        Misc::Vec3f mPosition;
        Misc::Vec3f mVelocity;
        float mYaw = 0;
        float mTurn = 0;
        float mForward = 0;
        float mRight = 0;
        float mSpeed = 0;
        float mScanDelay = 0;
        bool mSeen = false;
        bool mAutomatic = true;
        bool mLocal = false;
        bool mFirstPerson = false;
        bool mGrounded = true;
        bool mSwimming = false;
        bool mRunning = false;
        bool mSneaking = false;
        bool mShowEquipment = false;
        bool mShowAmmunition = false;
        std::optional<bool> mShowOffhand;
        bool mOffhandOverridden = false;
        bool mDead = false;
    };

    // One presentation per CLIENT world. No motion or animation keys feed back into the simulation.
    class ActorPresentation
    {
    public:
        void attach(Runtime& runtime, WorldBindings& view);
        void beginFrame(float seconds, double clock);
        void observe(const ObjectPtr& node, const MWWorld::Ptr& ptr, bool swimming, const Movement* prediction = nullptr,
            bool grounded = true, float speed = 0);
        void finishFrame();
        void prepareRender();
        void render();
        void play(const std::shared_ptr<AnimationTrack>& track);
        void stop(AnimationTrack& track);
        void pushAnimator(lua_State* lua, const ObjectPtr& actor);
        void pushAnimators(lua_State* lua);
        WorldBindings& bindings() const { return *mView; }
        RuntimeSignal& signal() const { return mRuntime->createSignal(); }
        double clock() const { return mClock; }

    private:
        void updateHead(PresentedActor& actor);
        void animate(PresentedActor& actor);
        void retire(AnimationTrack& track);
        WorldBindings* mView = nullptr;
        Runtime* mRuntime = nullptr;
        float mSeconds = 0;
        double mClock = 0;
        bool mReady = false;
        std::map<std::string, std::shared_ptr<PresentedActor>, std::less<>> mActors;
        std::vector<std::pair<RuntimeSignal*, std::string>> mEvents;
    };
}

#endif
