#include "animblendcontroller.hpp"

#include "rotatecontroller.hpp"

#include <components/debug/debuglog.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/actorbindings.hpp>
#include <components/sceneutil/animblendrules.hpp>
#include <components/sceneutil/controllersource.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <numbers>
#include <unordered_map>
#include <vector>

namespace MWRender
{
    namespace
    {
        using EasingFn = float (*)(float);
        using Index = Render::SceneIndex;

        // Animation Easing/Blending functions
        namespace Easings
        {
            float linear(float x)
            {
                return x;
            }

            float sineOut(float x)
            {
                return std::sin((x * std::numbers::pi_v<float>) / 2.f);
            }

            float sineIn(float x)
            {
                return 1.f - std::cos((x * std::numbers::pi_v<float>) / 2.f);
            }

            float sineInOut(float x)
            {
                return -(std::cos(std::numbers::pi_v<float> * x) - 1.f) / 2.f;
            }

            float cubicOut(float t)
            {
                float t1 = 1.f - t;
                return 1.f - (t1 * t1 * t1); // (1-t)^3
            }

            float cubicIn(float x)
            {
                return x * x * x; // x^3
            }

            float cubicInOut(float x)
            {
                if (x < 0.5f)
                {
                    return 4.f * x * x * x; // 4x^3
                }
                else
                {
                    float x2 = -2.f * x + 2.f;
                    return 1.f - (x2 * x2 * x2) / 2.f; // (1 - (-2x + 2)^3)/2
                }
            }

            float quartOut(float t)
            {
                float t1 = 1.f - t;
                return 1.f - (t1 * t1 * t1 * t1); // (1-t)^4
            }

            float quartIn(float t)
            {
                return t * t * t * t; // t^4
            }

            float quartInOut(float x)
            {
                if (x < 0.5f)
                {
                    return 8.f * x * x * x * x; // 8x^4
                }
                else
                {
                    float x2 = -2.f * x + 2.f;
                    return 1.f - (x2 * x2 * x2 * x2) / 2.f; // 1 - ((-2x + 2)^4)/2
                }
            }

            float springOutGeneric(float x, float lambda)
            {
                // Higher lambda = lower swing amplitude. 1 = 150% swing amplitude.
                // w is the frequency of oscillation in the easing func, controls the amount of overswing
                const float w = 1.5f * std::numbers::pi_v<float>; // 4.71238
                return 1.f - expf(-lambda * x) * std::cos(w * x);
            }

            float springOutWeak(float x)
            {
                return springOutGeneric(x, 4.f);
            }

            float springOutMed(float x)
            {
                return springOutGeneric(x, 3.f);
            }

            float springOutStrong(float x)
            {
                return springOutGeneric(x, 2.f);
            }

            float springOutTooMuch(float x)
            {
                return springOutGeneric(x, 1.f);
            }

            const std::unordered_map<std::string, EasingFn> easingsMap = {
                { "linear", Easings::linear },
                { "sineOut", Easings::sineOut },
                { "sineIn", Easings::sineIn },
                { "sineInOut", Easings::sineInOut },
                { "cubicOut", Easings::cubicOut },
                { "cubicIn", Easings::cubicIn },
                { "cubicInOut", Easings::cubicInOut },
                { "quartOut", Easings::quartOut },
                { "quartIn", Easings::quartIn },
                { "quartInOut", Easings::quartInOut },
                { "springOutWeak", Easings::springOutWeak },
                { "springOutMed", Easings::springOutMed },
                { "springOutStrong", Easings::springOutStrong },
                { "springOutTooMuch", Easings::springOutTooMuch },
            };
        }

        struct Transition
        {
            AnimBlendStateData mState;
            std::shared_ptr<const Resource::AnimationTrack> mTrack;
            std::shared_ptr<SceneUtil::ControllerSource> mClock;
            EasingFn mEasing = Easings::sineOut;
            float mDuration = 0;
            std::optional<double> mStart;

            void bind(std::shared_ptr<const Resource::AnimationTrack> track,
                std::shared_ptr<SceneUtil::ControllerSource> clock, const AnimBlendStateData& state,
                const SceneUtil::AnimBlendRules* rules)
            {
                mClock = std::move(clock);
                if (mTrack == track && mState.mGroupname == state.mGroupname && mState.mStartKey == state.mStartKey)
                    return;
                mDuration = 0;
                mStart.reset();
                if (rules)
                {
                    if (auto rule = rules->findBlendingRule(
                            mState.mGroupname, mState.mStartKey, state.mGroupname, state.mStartKey))
                    {
                        const auto it = Easings::easingsMap.find(rule->mEasing);
                        if (it != Easings::easingsMap.end())
                        {
                            mEasing = it->second;
                            mDuration = rule->mDuration;
                        }
                        else
                            Log(Debug::Warning) << "Unknown animation easing " << rule->mEasing;
                    }
                }
                mTrack = std::move(track);
                mState = state;
            }

            float factor(double time)
            {
                if (!mStart)
                    mStart = time;
                if (mDuration <= 0. || time >= *mStart + mDuration)
                    return 1.f;
                return mEasing(std::max(0.f, static_cast<float>((time - *mStart) / mDuration)));
            }
        };

        // Keep rotation independent of scale. NIF tracks can animate only one component,
        // including a scale of zero, and aiming must never feed back into the next sample.
        struct LocalPose
        {
            glm::vec3 mTranslation{};
            glm::dquat mRotation{ 1., 0., 0., 0. };
            glm::dvec3 mScale{ 1. };

            explicit LocalPose(const glm::dmat4& matrix)
                : mTranslation(matrix[3])
            {
                glm::dmat3 basis(matrix);
                for (int i = 0; i < 3; ++i)
                {
                    mScale[i] = glm::length(basis[i]);
                    if (mScale[i] != 0.)
                        basis[i] /= mScale[i];
                }
                if (glm::determinant(basis) < 0.)
                {
                    mScale.x = -mScale.x;
                    basis[0] = -basis[0];
                }
                if (glm::determinant(basis) > 0.)
                    mRotation = glm::normalize(glm::quat_cast(basis));
            }

            glm::dmat4 matrix() const
            {
                auto local = glm::scale(glm::mat4_cast(mRotation), mScale);
                local[3] = glm::dvec4(mTranslation, 1.);
                return local;
            }

            void apply(const Render::KeyTransform& value)
            {
                if (value.mTranslation)
                    mTranslation = *value.mTranslation;
                if (value.mRotation)
                    mRotation = *value.mRotation;
                if (value.mScale)
                    mScale = glm::dvec3(*value.mScale);
            }
        };

        struct Channel
        {
            Index mIndex;
            LocalPose mLocal;
            LocalPose mFrom;
            Transition mBlend;
            bool mActive = false;
            bool mAccumulate = false;
            const Resource::SceneModel::Channel* mTrackChannel = nullptr;
            std::vector<std::shared_ptr<RotateController>> mRotations;

            Channel(Index index, const glm::dmat4& matrix)
                : mIndex(index)
                , mLocal(matrix)
                , mFrom(mLocal)
            {
            }
        };

    }

    struct AnimationPose::Impl
    {
        SceneUtil::ActorBindings& mBindings;
        std::unordered_map<size_t, Channel> mChannels;
        std::vector<Channel*> mOrder;
        std::uint64_t mRevision = 0;
        bool mDirty = true;

        explicit Impl(SceneUtil::ActorBindings& bindings)
            : mBindings(bindings)
        {
        }

        Channel& channel(Index id)
        {
            auto it = mChannels.find(id.mSlot);
            if (it != mChannels.end() && it->second.mIndex != id)
                mChannels.erase(it);
            return mChannels.try_emplace(id.mSlot, id, mBindings.scene().local(id)).first->second;
        }

        void adoptTracks()
        {
            const auto& scene = mBindings.scene();
            std::erase_if(mChannels, [&](const auto& pair) { return !scene.contains(pair.second.mIndex); });
            mBindings.forEachModel([&](const Resource::SceneModel& model, std::span<const Index> indices) {
                for (const auto& track : model.mTracks)
                    channel(indices[track.mIndex]).mTrackChannel = &track;
            });
            mRevision = mBindings.revision();
        }

        void rebuild()
        {
            mOrder.clear();
            if (mRevision != mBindings.revision())
                adoptTracks();
            for (const auto id : mBindings.order())
            {
                const auto found = mChannels.find(id.mSlot);
                if (found == mChannels.end())
                    continue;
                auto& item = found->second;
                if (!item.mActive || !item.mBlend.mStart)
                    item.mFrom = item.mLocal;
                if (item.mTrackChannel || item.mActive || !item.mRotations.empty())
                    mOrder.push_back(&item);
            }
            mDirty = false;
        }

        void update(Channel& item, double time, const glm::vec3& accumulate, float clipTime)
        {
            const auto& scene = mBindings.scene();
            const auto parent = scene.parent(item.mIndex);
            auto& pose = item.mLocal;
            if (item.mTrackChannel)
            {
                const float input = mBindings.trackTime(item.mIndex, item.mTrackChannel->mAutoPlay, time, clipTime);
                pose.apply(item.mTrackChannel->mTrack.sample(input, pose.mScale));
            }
            if (item.mActive)
            {
                auto& transition = item.mBlend;
                auto key = transition.mTrack->sample(transition.mClock->getValue(time), pose.mScale);
                const float factor = transition.factor(time);
                if (factor != 1.f)
                    key = Render::blendKey(key, item.mFrom.mTranslation, item.mFrom.mRotation, factor);
                pose.apply(key);
            }
            auto matrix = pose.matrix();
            if (item.mAccumulate)
                for (int i = 0; i < 3; ++i)
                    if (accumulate[i] != 0.f)
                        matrix[3][i] = 0.;
            if (!item.mRotations.empty())
            {
                const auto world = scene.transform(parent);
                for (const auto& offset : item.mRotations)
                    offset->apply(matrix, world);
            }
            mBindings.publish(item.mIndex, matrix);
        }
    };

    AnimationPose::AnimationPose(SceneUtil::ActorBindings& bindings)
        : mImpl(std::make_unique<Impl>(bindings))
    {
    }

    AnimationPose::~AnimationPose() = default;

    void AnimationPose::clearTracks()
    {
        for (auto& [slot, item] : mImpl->mChannels)
        {
            // Do not leave an offset baked into a joint that loses its clip.
            if (!item.mRotations.empty() && !item.mAccumulate && mImpl->mBindings.scene().contains(item.mIndex))
                mImpl->mBindings.publish(item.mIndex, item.mLocal.matrix());
            item.mActive = false;
            item.mAccumulate = false;
            item.mRotations.clear();
        }
        mImpl->mDirty = true;
    }

    void AnimationPose::bind(Index id, std::shared_ptr<const Resource::AnimationTrack> track,
        std::shared_ptr<SceneUtil::ControllerSource> clock, const AnimBlendStateData& state,
        const SceneUtil::AnimBlendRules* rules, bool accumulate)
    {
        auto& item = mImpl->channel(id);
        item.mBlend.bind(std::move(track), std::move(clock), state, rules);
        item.mActive = true;
        item.mAccumulate = accumulate;
        mImpl->mDirty = true;
    }

    std::shared_ptr<RotateController> AnimationPose::rotate(Index id, bool requireTrack)
    {
        if (!id)
            return {};
        auto& item = mImpl->channel(id);
        if (requireTrack && !item.mActive)
            return {};
        mImpl->mDirty = true;
        return item.mRotations.emplace_back(std::make_shared<RotateController>());
    }

    void AnimationPose::update(double time, const glm::vec3& accumulate, float clipTime)
    {
        if (mImpl->mDirty || mImpl->mRevision != mImpl->mBindings.revision())
            mImpl->rebuild();
        for (auto* item : mImpl->mOrder)
            mImpl->update(*item, time, accumulate, clipTime);
        mImpl->mBindings.finishPose(time, clipTime);
    }
}
