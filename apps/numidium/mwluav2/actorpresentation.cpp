#include "actorpresentation.hpp"
#include "classes/animator.hpp"
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/character.hpp"
#include "../mwrender/actoranimation.hpp"
#include "../mwworld/cell.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"

#include <components/esm3/loadgmst.hpp>

#include <cmath>
#include <numbers>

namespace LuaV2
{
    namespace
    {
        template <class T>
        T attribute(const Attributes& values, std::string_view key, T fallback)
        {
            const auto it = values.find(key);
            if (it != values.end())
                if (const auto* value = std::get_if<T>(&it->second))
                    return *value;
            return fallback;
        }

        // Animation keys can also trigger gameplay in CharacterController. Only consume cosmetic keys here.
        class VisualKeys final : public MWRender::Animation::TextKeyListener
        {
        public:
            VisualKeys(PresentedActor& actor, std::vector<std::pair<RuntimeSignal*, std::string>>& events)
                : mActor(actor)
                , mEvents(events)
                , mOriginal(actor.mAnimation->getTextKeyListener())
            {
                actor.mAnimation->setTextKeyListener(this);
            }

            ~VisualKeys() override { mActor.mAnimation->setTextKeyListener(mOriginal); }

            void handleTextKey(std::string_view group, SceneUtil::TextKeyMap::ConstIterator key,
                const SceneUtil::TextKeyMap&) override
            {
                MWMechanics::playAnimationSound(mActor.mPtr, key->second);
                for (const auto& [priority, track] : mActor.mLayers)
                    if (track->mName == group && track->mKeyReached)
                        mEvents.emplace_back(track->mKeyReached, key->second);
            }

        private:
            PresentedActor& mActor;
            std::vector<std::pair<RuntimeSignal*, std::string>>& mEvents;
            MWRender::Animation::TextKeyListener* mOriginal;
        };

        void invalidate(PresentedActor& actor)
        {
            for (auto* signal : actor.mSignals)
                signal->invalidate();
        }

        bool visible(const PresentedActor& actor, const PresentedActor& other)
        {
            if (&actor == &other || other.mDead || !other.mNode->mValid)
                return false;
            const auto& values = other.mNode->mState.mAttributes;
            if (attribute(values, "Invisibility", 0.) > 0 || attribute(values, "Chameleon", 0.) >= 100)
                return false;
            // Native mechanics are paused, so its cached LOS results can be stale.
            auto& world = *MWBase::Environment::get().getWorld();
            const Misc::Vec3f from = Misc::translation(world.getActorHeadTransform(actor.mPtr));
            const Misc::Vec3f delta = Misc::translation(world.getActorHeadTransform(other.mPtr)) - from;
            return world.getDistToNearestRayHit(from, delta, delta.length(), false) >= delta.length();
        }

        std::string nearestActor(const PresentedActor& actor,
            const std::map<std::string, std::shared_ptr<PresentedActor>, std::less<>>& actors)
        {
            const auto& settings = MWBase::Environment::get().getESMStore()->get<ESM::GameSetting>();
            const auto* distance = settings.search("fMaxHeadTrackDistance");
            if (!distance)
                return {};

            float range = distance->mValue.getFloat();
            const auto& cell = *actor.mPtr.getCell()->getCell();
            if (!cell.isExterior() && !cell.isQuasiExterior())
                if (const auto* mult = settings.search("fInteriorHeadTrackMult"))
                    range *= mult->mValue.getFloat();

            const Misc::Vec3f forward(std::sin(actor.mYaw), std::cos(actor.mYaw), 0);
            float closest = range * range;
            std::string result;
            for (const auto& [id, other] : actors)
            {
                const auto offset = other->mPosition - actor.mPosition;
                // A cosmetic glance must not give away a hidden player.
                if (offset.length2() > closest || offset * forward <= 0 || other->mSneaking)
                    continue;
                if (visible(actor, *other))
                {
                    closest = offset.length2();
                    result = id;
                }
            }
            return result;
        }
    }

    void ActorPresentation::attach(Runtime& runtime, WorldBindings& view)
    {
        mRuntime = &runtime;
        mView = &view;
        registerAnimationService(runtime, *this);
    }

    void ActorPresentation::beginFrame(float seconds, double clock)
    {
        mSeconds = seconds;
        mClock = clock;
        for (const auto& [id, actor] : mActors)
            actor->mSeen = false;
    }

    void ActorPresentation::observe(const ObjectPtr& node, const MWWorld::Ptr& ptr, bool swimming,
        const Movement* prediction, bool grounded, float speed)
    {
        auto& world = *MWBase::Environment::get().getWorld();
        auto* animation = world.getAnimation(ptr);
        if (!animation || !ptr.getRefData().getBaseNode())
            return;

        const auto& state = node->mState;
        const auto& values = state.mAttributes;
        auto& current = mActors[state.mId];
        const bool local = prediction != nullptr;
        const bool firstPerson = local && world.isFirstPerson();
        const auto& transform = ptr.getRefData().getPosition();
        const auto position = transform.asVec3();
        const float yaw = transform.rot[2];
        if (!current || current->mNode != node || current->mPtr != ptr)
        {
            if (current)
                invalidate(*current);
            current = std::make_shared<PresentedActor>();
            current->mNode = node;
            current->mPosition = position;
            current->mYaw = yaw;
            // Distribute line of sight checks over the scan interval when many actors stream in.
            current->mScanDelay = static_cast<float>(std::hash<std::string>{}(state.mId) % 300) / 1000;
        }

        auto& actor = *current;
        actor.mPtr = ptr;
        actor.mSeen = true;
        actor.mLocal = local;
        actor.mGrounded = local ? grounded : state.mGrounded;
        actor.mSwimming = swimming;
        actor.mRunning = local ? prediction->mRun : attribute(values, "Running", false);
        actor.mSneaking = local ? prediction->mSneak : attribute(values, "Sneaking", false);
        actor.mDead = attribute(values, "Dead", false);
        actor.mStance = local ? (prediction->mStance == Stance::Weapon ? "Weapon"
                    : prediction->mStance == Stance::Spell ? "Spell" : "Nothing")
                              : attribute(values, "Stance", std::string("Nothing"));

        if (actor.mAnimation != animation || actor.mFirstPerson != firstPerson)
        {
            actor.mAnimation = animation;
            actor.mFirstPerson = firstPerson;
            for (auto& [priority, track] : actor.mLayers)
                track->mRestart = true;
        }

        const auto delta = position - actor.mPosition;
        if (mSeconds > 0)
        {
            const float blend = 1.f - std::exp(-mSeconds * 14);
            actor.mVelocity
                = delta.length2() > 65536 ? Misc::Vec3f() : actor.mVelocity * (1 - blend) + delta * (blend / mSeconds);
            actor.mTurn = std::remainder(yaw - actor.mYaw, 2 * std::numbers::pi_v<float>) / mSeconds;
        }
        actor.mPosition = position;
        actor.mYaw = yaw;
        const auto& velocity = actor.mVelocity;
        actor.mSpeed = local ? speed : std::hypot(velocity.x(), velocity.y());
        actor.mForward = local ? prediction->mForward : velocity.x() * std::sin(yaw) + velocity.y() * std::cos(yaw);
        actor.mRight = local ? prediction->mRight : velocity.x() * std::cos(yaw) - velocity.y() * std::sin(yaw);
    }

    void ActorPresentation::finishFrame()
    {
        std::erase_if(mActors, [](const auto& entry) {
            if (entry.second->mSeen)
                return false;
            invalidate(*entry.second);
            return true;
        });
        mReady = true;
    }

    void ActorPresentation::prepareRender()
    {
        // Cell streaming and model replacement may happen after the input/prediction step.
        const auto& world = *MWBase::Environment::get().getWorld();
        std::erase_if(mActors, [&](const auto& entry) {
            auto& actor = *entry.second;
            if (actor.mNode->mValid && world.getActiveCells().contains(actor.mPtr.getCell())
                && world.getAnimation(MWWorld::ConstPtr(actor.mPtr)) == actor.mAnimation)
                return false;
            invalidate(actor);
            return true;
        });
    }

    void ActorPresentation::updateHead(PresentedActor& actor)
    {
        if (!actor.mAnimation->hasNode("Bip01 Head"))
            return;
        const auto& values = actor.mNode->mState.mAttributes;
        const bool canLook = !actor.mDead && !actor.mFirstPerson && !attribute(values, "KnockedDown", false)
            && attribute(values, "Paralyze", 0.) <= 0;
        actor.mScanDelay -= mSeconds;
        if (!canLook)
            actor.mGaze.clear();
        else if (actor.mScanDelay <= 0)
        {
            actor.mScanDelay = 0.3f;
            auto target = attribute(values, "LookTarget", std::string{});
            if (target.empty())
                target = attribute(values, "CombatTarget", std::string{});
            if (target.empty())
                target = attribute(values, "ConversationTarget", actor.mLookTarget);
            actor.mGaze.clear();
            if (const auto it = mActors.find(target); it != mActors.end())
            {
                if (visible(actor, *it->second))
                    actor.mGaze = target;
            }
            else if (target.empty() && actor.mAutomatic && !attribute(values, "InCombat", false))
                actor.mGaze = nearestActor(actor, mActors);
        }
        const auto it = mActors.find(actor.mGaze);
        MWMechanics::updateHeadRotation(actor.mPtr, *actor.mAnimation,
            it == mActors.end() ? MWWorld::ConstPtr() : MWWorld::ConstPtr(it->second->mPtr), mSeconds);
    }

    void ActorPresentation::retire(AnimationTrack& track)
    {
        track.mPlaying = false;
        if (track.mStopped)
            mEvents.emplace_back(track.mStopped, track.mName);
    }

    void ActorPresentation::stop(AnimationTrack& track)
    {
        if (auto actor = track.mOwner.lock(); actor && track.mPlaying)
        {
            actor->mDisabled.push_back(track.mName);
            actor->mLayers.erase(track.mPriority);
            retire(track);
        }
    }

    void ActorPresentation::play(const std::shared_ptr<AnimationTrack>& track)
    {
        const auto actor = track->mOwner.lock();
        if (!actor)
            throw std::runtime_error("Animator is no longer available");
        std::erase_if(actor->mLayers, [&](const auto& entry) {
            auto& prior = *entry.second;
            if (entry.first != track->mPriority && prior.mName != track->mName)
                return false;
            actor->mDisabled.push_back(prior.mName);
            if (&prior != track.get())
                retire(prior);
            return true;
        });
        track->mPlaying = track->mRestart = true;
        actor->mLayers.emplace(track->mPriority, track);
    }

    void ActorPresentation::animate(PresentedActor& actor)
    {
        auto& animation = *actor.mAnimation;
        VisualKeys keys(actor, mEvents);
        animation.enableHeadAnimation(!actor.mDead);
        if (animation.getWeaponsShown() != actor.mShowEquipment)
            animation.showWeapons(actor.mShowEquipment);
        if (actor.mShowOffhand || actor.mOffhandOverridden)
        {
            const bool show = actor.mShowOffhand ? *actor.mShowOffhand : animation.updateCarriedLeftVisible({});
            if (animation.getCarriedLeftShown() != show)
                animation.showCarriedLeft(show);
            actor.mOffhandOverridden = actor.mShowOffhand.has_value();
        }
        // Compare against the actual model since rebuilding equipment or changing the camera
        // can replace the attachment even when the requested visibility has not changed.
        if (auto* model = dynamic_cast<MWRender::ActorAnimation*>(&animation))
        {
            const bool visible = actor.mShowEquipment && actor.mShowAmmunition;
            if (model->isArrowAttached() != visible)
            {
                if (visible)
                    animation.attachArrow();
                else
                    animation.detachArrow();
            }
        }
        updateHead(actor);

        for (const auto& group : actor.mDisabled)
            animation.disable(group);
        actor.mDisabled.clear();

        for (const auto& [priority, track] : actor.mLayers)
        {
            if (!track->mRestart)
            {
                animation.adjustSpeedMult(track->mName, track->mSpeed);
                continue;
            }
            animation.disable(track->mName);
            const auto loops = track->mLooped ? track->mLoopCount.value_or(std::numeric_limits<unsigned>::max()) : 0;
            animation.play(track->mName, track->mBlendPriority, track->mMask, !track->mHold, track->mSpeed,
                track->mStart, track->mStop, track->mProgress, loops, track->mLooped);
            track->mRestart = false;
        }

        // Prediction or the server already moved the actor. Never apply root motion a second time.
        animation.runAnimation(mSeconds);
        std::erase_if(actor.mLayers, [&](auto& entry) {
            auto& track = *entry.second;
            const bool active = animation.getInfo(track.mName, &track.mProgress);
            if (active && (track.mHold || animation.isPlaying(track.mName)))
                return false;
            retire(track);
            return true;
        });
    }

    void ActorPresentation::render()
    {
        if (!mReady)
            return;
        mReady = false;
        for (const auto& [id, actor] : mActors)
            if (actor->mNode->mValid)
                animate(*actor);

        // Dispatch only after all scene graph walks. A handler may play or stop tracks.
        for (const auto& [signal, key] : std::exchange(mEvents, {}))
            signal->emit(std::string_view(key));
    }
}
