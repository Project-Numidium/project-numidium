#ifndef NUMIDIUM_COMPONENTS_NIF_ANIMATION_HPP
#define NUMIDIUM_COMPONENTS_NIF_ANIMATION_HPP

#include "controller.hpp"
#include "data.hpp"
#include "niffile.hpp"
#include "nifkey.hpp"
#include <components/misc/vector.hpp>

#include <components/render/actor.hpp>
#include <components/sceneutil/textkeymap.hpp>

#include <algorithm>
#include <functional>
#include <map>
#include <type_traits>

namespace Nif
{
    struct NiTextKeyExtraData;
    void extractTextKeys(const NiTextKeyExtraData* keys, SceneUtil::TextKeyMap& target);
    // Controllers belong to the file. Copy their tracks before releasing the file.
    using AddTrack = std::function<bool(const std::string&, const NiKeyframeController*)>;
    void readKeyframes(FileView nif, SceneUtil::TextKeyMap& textKeys, const AddTrack& addTrack);

    class ControllerTime
    {
        float mFrequency;
        float mPhase;
        float mStartTime;
        float mStopTime;
        Nif::NiTimeController::ExtrapolationMode mExtrapolationMode;

    public:
        explicit ControllerTime(const NiTimeController* ctrl);
        float calculate(float value) const;
        float getMaximum() const;
    };

    // interpolation of keyframes
    template <typename MapT>
    class ValueInterpolator
    {
        typename MapT::MapType::const_iterator retrieveKey(float time) const
        {
            // retrieve the current position in the map, optimized for the most common case
            // where time moves linearly along the keyframe track
            if (mLastHighKey != mKeys->mKeys.end())
            {
                if (time > mLastHighKey->first)
                {
                    // try if we're there by incrementing one
                    ++mLastLowKey;
                    ++mLastHighKey;
                }
                if (mLastHighKey != mKeys->mKeys.end() && time >= mLastLowKey->first && time <= mLastHighKey->first)
                    return mLastHighKey;
            }

            return std::lower_bound(mKeys->mKeys.begin(), mKeys->mKeys.end(), time,
                [](const typename MapT::MapType::value_type& key, float t) { return key.first < t; });
        }

    public:
        using ValueT = typename MapT::ValueType;

        ValueInterpolator() = default;

        template <class T,
            typename = std::enable_if_t<
                std::conjunction_v<std::disjunction<std::is_same<ValueT, float>, std::is_same<ValueT, Misc::Vec3f>,
                                       std::is_same<ValueT, bool>, std::is_same<ValueT, Misc::Vec4f>>,
                    std::is_same<decltype(T::mDefaultValue), ValueT>>,
                T>>
        ValueInterpolator(const T* interpolator)
            : mDefaultVal(interpolator->mDefaultValue)
        {
            if (interpolator->mData.empty())
                return;
            mKeys = interpolator->mData->mKeyList;
            if (mKeys)
            {
                mLastLowKey = mKeys->mKeys.end();
                mLastHighKey = mKeys->mKeys.end();
            }
        }

        ValueInterpolator(std::shared_ptr<const MapT> keys, ValueT defaultVal = ValueT())
            : mKeys(keys)
            , mDefaultVal(defaultVal)
        {
            if (keys)
            {
                mLastLowKey = mKeys->mKeys.end();
                mLastHighKey = mKeys->mKeys.end();
            }
        }

        ValueT interpKey(float time) const
        {
            if (empty())
                return mDefaultVal;

            const typename MapT::MapType& keys = mKeys->mKeys;

            if (time <= keys.front().first)
                return keys.front().second.mValue;

            if (time >= keys.back().first)
                return keys.back().second.mValue;
            typename MapT::MapType::const_iterator it = retrieveKey(time);

            // now do the actual interpolation
            if (it != keys.end())
            {
                // cache for next time
                mLastHighKey = it;
                mLastLowKey = --it;

                const float highTime = mLastHighKey->first;
                const float lowTime = mLastLowKey->first;
                if (highTime == lowTime)
                    return mLastLowKey->second.mValue;

                const float a = (time - lowTime) / (highTime - lowTime);

                return interpolate(mLastLowKey->second, mLastHighKey->second, a, mKeys->mInterpolationType);
            }

            return keys.back().second.mValue;
        }

        bool empty() const { return !mKeys || mKeys->mKeys.empty(); }

    private:
        template <typename ValueType>
        ValueType interpolate(
            const Nif::KeyT<ValueType>& a, const Nif::KeyT<ValueType>& b, float fraction, unsigned int type) const
        {
            switch (type)
            {
                case Nif::InterpolationType_Constant:
                    return fraction > 0.5f ? b.mValue : a.mValue;
                case Nif::InterpolationType_Quadratic:
                case Nif::InterpolationType_TCB:
                {
                    // Using a cubic Hermite spline.
                    // b1(t) = 2t^3  - 3t^2 + 1
                    // b2(t) = -2t^3 + 3t^2
                    // b3(t) = t^3 - 2t^2 + t
                    // b4(t) = t^3 - t^2
                    // f(t) = a.mValue * b1(t) + b.mValue * b2(t) + a.mOutTan * b3(t) + b.mInTan * b4(t)
                    const float t = fraction;
                    const float t2 = t * t;
                    const float t3 = t2 * t;
                    const float b1 = 2.f * t3 - 3.f * t2 + 1;
                    const float b2 = -2.f * t3 + 3.f * t2;
                    const float b3 = t3 - 2.f * t2 + t;
                    const float b4 = t3 - t2;
                    return a.mValue * b1 + b.mValue * b2 + a.mOutTan * b3 + b.mInTan * b4;
                }
                default:
                    return a.mValue + ((b.mValue - a.mValue) * fraction);
            }
        }
        glm::dquat interpolate(
            const Nif::KeyT<glm::dquat>& a, const Nif::KeyT<glm::dquat>& b, float fraction, unsigned int type) const
        {
            switch (type)
            {
                case Nif::InterpolationType_Constant:
                    return fraction > 0.5f ? b.mValue : a.mValue;
                case InterpolationType_Quadratic:
                case InterpolationType_TCB:
                {
                    // Hemisphere alignment happens once on import. Do not flip a control independently.
                    const auto arc = [](const glm::dquat& x, const glm::dquat& y, double t) {
                        const double angle = std::acos(std::clamp(glm::dot(x, y), -1., 1.));
                        const double sine = std::sin(angle);
                        if (sine < 0.001)
                            return x;
                        return x * (std::sin((1 - t) * angle) / sine) + y * (std::sin(t * angle) / sine);
                    };
                    return arc(arc(a.mValue, b.mValue, fraction), arc(a.mOutTan, b.mInTan, fraction),
                        2. * fraction * (1. - fraction));
                }
                default:
                {
                    return glm::slerp(a.mValue, b.mValue, static_cast<double>(fraction));
                }
            }
        }

        mutable typename MapT::MapType::const_iterator mLastLowKey;
        mutable typename MapT::MapType::const_iterator mLastHighKey;

        std::shared_ptr<const MapT> mKeys;

        ValueT mDefaultVal = ValueT();
    };

    using QuaternionInterpolator = ValueInterpolator<Nif::QuaternionKeyMap>;
    using FloatInterpolator = ValueInterpolator<Nif::FloatKeyMap>;
    using Vec3Interpolator = ValueInterpolator<Nif::Vector3KeyMap>;
    using Vec4Interpolator = ValueInterpolator<Nif::Vector4KeyMap>;
    using BoolInterpolator = ValueInterpolator<Nif::BoolKeyMap>;

    bool autoPlay(const NIFFile& file);
    bool managed(const NiTimeController& controller);

    class PathSampler
    {
        Vec3Interpolator mPath;
        FloatInterpolator mPercent;
        unsigned mFlags, mAxis;
        float mBank, mMaxTurn = 0;
        std::vector<float> mLengths;
        float wrap(float t) const;
        glm::vec3 point(float t) const;
        glm::vec3 tangent(float t) const;
        float turn(float t) const;

    public:
        PathSampler(Vec3Interpolator path, FloatInterpolator percent, unsigned flags, unsigned axis, float bank);
        explicit PathSampler(const NiPathController& path);
        explicit PathSampler(const NiPathInterpolator& path);
        Render::KeyTransform sample(float time) const;
    };

    class TransformTrack
    {
    public:
        TransformTrack() = default;
        explicit TransformTrack(const NiKeyframeController* controller);
        explicit TransformTrack(const NiKeyframeData& data);
        Misc::Vec3f getTranslation(float time) const;
        Render::KeyTransform sample(float time) const;

    private:
        std::optional<PathSampler> mPath;
        QuaternionInterpolator mRotations;

        FloatInterpolator mXRotations;
        FloatInterpolator mYRotations;
        FloatInterpolator mZRotations;

        Vec3Interpolator mTranslations;
        FloatInterpolator mScales;

        Nif::NiKeyframeData::AxisOrder mAxisOrder{ Nif::NiKeyframeData::AxisOrder::Order_XYZ };

        void setKeys(const Nif::NiKeyframeData* keydata);
        glm::dquat getXYZRotation(float time) const;
    };

    std::vector<Render::Joint> describeSkeleton(const NIFFile& file);
    struct Channel
    {
        Nif::NiQuatTransform mBase;
        const Nif::NiBSplineCompTransformInterpolator* mSpline = nullptr;
        std::optional<TransformTrack> mKeys;
    };

    struct ActorClip
    {
        float mStart = 0;
        float mDuration = 1;
        std::map<std::string, Channel> mTracks;

        Nif::NIFFilePtr mFile;

        void load(NIFFilePtr file);
        glm::mat4 sample(const Channel& channel, float time, glm::mat4 matrix) const;
    };
}

#endif
