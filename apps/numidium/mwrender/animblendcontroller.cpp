#include "animblendcontroller.hpp"

#include "rotatecontroller.hpp"

#include <components/debug/debuglog.hpp>
#include <components/misc/convert.hpp>
#include <components/nifosg/controller.hpp>
#include <components/sceneutil/actorbindings.hpp>
#include <components/sceneutil/animblendrules.hpp>
#include <components/sceneutil/morphgeometry.hpp>
#include <components/sceneutil/osgacontroller.hpp>

#include <osgAnimation/Bone>
#include <osgAnimation/UpdateBone>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <unordered_map>
#include <variant>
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
                return std::sin((x * osg::PIf) / 2.f);
            }

            float sineIn(float x)
            {
                return 1.f - std::cos((x * osg::PIf) / 2.f);
            }

            float sineInOut(float x)
            {
                return -(std::cos(osg::PIf * x) - 1.f) / 2.f;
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
                const float w = 1.5f * osg::PIf; // 4.71238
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
            osg::ref_ptr<SceneUtil::KeyframeController> mTrack;
            EasingFn mEasing = Easings::sineOut;
            float mDuration = 0;
            std::optional<double> mStart;

            void bind(SceneUtil::KeyframeController& track, const AnimBlendStateData& state,
                const SceneUtil::AnimBlendRules* rules)
            {
                if (mTrack == &track && mState.mGroupname == state.mGroupname && mState.mStartKey == state.mStartKey)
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
                mTrack = &track;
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

        struct LookAt
        {
            osg::ref_ptr<NifOsg::LookAtController> mTrack;
            Index mTarget;
        };

        using AuthoredTrack = std::variant<osg::ref_ptr<NifOsg::KeyframeController>,
            osg::ref_ptr<NifOsg::PathController>, osg::ref_ptr<NifOsg::GeomMorpherController>,
            osg::ref_ptr<NifOsg::VisController>, osg::ref_ptr<NifOsg::RollController>, LookAt>;

        struct Channel
        {
            Index mIndex;
            LocalPose mLocal;
            LocalPose mFrom;
            Transition mBlend;
            bool mActive = false;
            bool mAccumulate = false;
            bool mBone = false;
            std::vector<std::shared_ptr<RotateController>> mRotations;
            std::vector<AuthoredTrack> mAuthored;
            Channel* mDriver = nullptr;

            Channel(Index index, const glm::dmat4& matrix)
                : mIndex(index)
                , mLocal(matrix)
                , mFrom(mLocal)
            {
            }
        };

        std::optional<AuthoredTrack> authored(osg::Callback* cb, const SceneUtil::ActorBindings& bindings)
        {
            if (auto* look = dynamic_cast<NifOsg::LookAtController*>(cb))
                return LookAt{ look, look->target() ? bindings.index(*look->target()) : Index{} };
            if (auto* track = dynamic_cast<NifOsg::KeyframeController*>(cb))
                return osg::ref_ptr<NifOsg::KeyframeController>(track);
            if (auto* track = dynamic_cast<NifOsg::PathController*>(cb))
                return osg::ref_ptr<NifOsg::PathController>(track);
            if (auto* track = dynamic_cast<NifOsg::GeomMorpherController*>(cb))
                return osg::ref_ptr<NifOsg::GeomMorpherController>(track);
            if (auto* track = dynamic_cast<NifOsg::VisController*>(cb))
                return osg::ref_ptr<NifOsg::VisController>(track);
            if (auto* track = dynamic_cast<NifOsg::RollController*>(cb))
                return osg::ref_ptr<NifOsg::RollController>(track);
            return std::nullopt;
        }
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
            for (const auto id : mBindings.order())
            {
                auto* node = mBindings.node(id);
                const bool bone = dynamic_cast<osgAnimation::Bone*>(node) != nullptr;
                // Adopt the controller once, after game code has assigned its clock. Leave
                // material, light and particle callbacks on the simulation adapter.
                for (osg::ref_ptr<osg::Callback> cb = node->getUpdateCallback(); cb;)
                {
                    osg::ref_ptr<osg::Callback> next = cb->getNestedCallback();
                    if (auto track = authored(cb, mBindings))
                    {
                        channel(id).mAuthored.push_back(std::move(*track));
                        node->removeUpdateCallback(cb);
                    }
                    else if (bone && dynamic_cast<osgAnimation::UpdateBone*>(cb.get()))
                        node->removeUpdateCallback(cb);
                    cb = next;
                }
                if (bone)
                    channel(id).mBone = true;
            }
            mRevision = mBindings.revision();
        }

        void rebuild()
        {
            mOrder.clear();
            if (mRevision != mBindings.revision())
                adoptTracks();
            const auto& scene = mBindings.scene();
            for (const auto id : mBindings.order())
            {
                const auto found = mChannels.find(id.mSlot);
                if (found == mChannels.end())
                    continue;
                auto& item = found->second;
                item.mDriver = item.mActive ? &item : nullptr;
                if (item.mBone && !item.mDriver)
                {
                    for (auto parent = scene.parent(id); parent; parent = scene.parent(parent))
                    {
                        const auto it = mChannels.find(parent.mSlot);
                        if (it != mChannels.end() && it->second.mDriver)
                        {
                            item.mDriver = it->second.mDriver;
                            break;
                        }
                    }
                }
                if (!item.mDriver || !item.mDriver->mBlend.mStart)
                    item.mFrom = item.mLocal;
                if (item.mBone || item.mActive || !item.mAuthored.empty() || !item.mRotations.empty())
                    mOrder.push_back(&item);
            }
            mDirty = false;
        }

        void update(Channel& item, double time, const glm::vec3& accumulate)
        {
            auto* node = mBindings.node(item.mIndex);
            const auto& scene = mBindings.scene();
            const auto parent = scene.parent(item.mIndex);
            auto& pose = item.mLocal;
            double roll = 0.;
            bool transformed = item.mDriver || item.mBone || !item.mRotations.empty();
            const auto sampleAuthored = [&](const auto& track) {
                using T = std::decay_t<decltype(track)>;
                if constexpr (std::is_same_v<T, LookAt>)
                {
                    if (!scene.contains(track.mTarget))
                        return;
                    const auto dir = scene.transform(track.mTarget)[3] - scene.transform(item.mIndex)[3];
                    if (auto rotation = track.mTrack->sample(Misc::Convert::toOsg(glm::vec3(dir)),
                            Misc::Convert::toOsg(glm::mat4(scene.transform(parent)))))
                    {
                        pose.mRotation = Misc::Convert::toGlm(*rotation);
                        transformed = true;
                    }
                }
                else if (track->hasInput())
                {
                    const float input = track->inputAt(time);
                    using Controller = std::remove_pointer_t<decltype(track.get())>;
                    if constexpr (std::is_same_v<Controller, NifOsg::GeomMorpherController>)
                        track->sample(static_cast<SceneUtil::MorphGeometry*>(node), input);
                    else if constexpr (std::is_same_v<Controller, NifOsg::VisController>)
                        node->setNodeMask(track->mask(input));
                    else
                    {
                        transformed = true;
                        if constexpr (std::is_same_v<Controller, NifOsg::KeyframeController>)
                            pose.apply(track->sample(input));
                        else if constexpr (std::is_same_v<Controller, NifOsg::PathController>)
                        {
                            if (auto position = track->sample(input))
                                pose.mTranslation = Misc::Convert::toGlm(*position);
                        }
                        else
                            roll += track->angle(input, time);
                    }
                }
            };
            for (const auto& track : item.mAuthored)
                std::visit(sampleAuthored, track);
            if (!transformed)
                return;
            if (item.mDriver)
            {
                auto& transition = item.mDriver->mBlend;
                const float input = transition.mTrack->inputAt(time);
                Render::KeyTransform key;
                if (auto* nif = dynamic_cast<NifOsg::KeyframeController*>(transition.mTrack.get()))
                {
                    if (item.mActive)
                        key = nif->sample(input);
                }
                else if (auto* dae = dynamic_cast<SceneUtil::OsgAnimationController*>(transition.mTrack.get()))
                {
                    if (const auto matrix = dae->sample(input, node->getName()))
                    {
                        const LocalPose sample(Misc::Convert::toGlm(*matrix));
                        key.mTranslation = sample.mTranslation;
                        key.mRotation = sample.mRotation;
                        pose.mScale = sample.mScale;
                    }
                }
                const float factor = transition.factor(time);
                if (factor != 1.f)
                    key = Render::blendKey(key, item.mFrom.mTranslation, item.mFrom.mRotation, factor);
                pose.apply(key);
            }
            if (roll != 0.)
                pose.mRotation *= glm::angleAxis(roll, glm::dvec3(0., 0., 1.));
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
            if (item.mBone)
            {
                auto* bone = static_cast<osgAnimation::Bone*>(node);
                bone->setMatrixInSkeletonSpace(Misc::Convert::toOsg(glm::mat4(scene.transform(item.mIndex))));
            }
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

    void AnimationPose::bind(Index id, SceneUtil::KeyframeController& track, const AnimBlendStateData& state,
        const SceneUtil::AnimBlendRules* rules, bool accumulate)
    {
        auto& item = mImpl->channel(id);
        item.mBlend.bind(track, state, rules);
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

    void AnimationPose::update(double time, const glm::vec3& accumulate)
    {
        if (mImpl->mDirty || mImpl->mRevision != mImpl->mBindings.revision())
            mImpl->rebuild();
        for (auto* item : mImpl->mOrder)
            mImpl->update(*item, time, accumulate);
    }
}
