#include "animation.hpp"
#include <components/misc/vector.hpp>

#include <components/misc/convert.hpp>

#include "extra.hpp"
#include "node.hpp"
#include <components/debug/debuglog.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>

#include <cmath>
#include <set>

namespace Nif
{
    void extractTextKeys(const Nif::NiTextKeyExtraData* tk, SceneUtil::TextKeyMap& textkeys)
    {
        for (const Nif::NiTextKeyExtraData::TextKey& key : tk->mList)
        {
            std::vector<std::string> results;
            Misc::StringUtils::split(key.mText, results, "\r\n");
            for (std::string& result : results)
            {
                Misc::StringUtils::trim(result);
                Misc::StringUtils::lowerCaseInPlace(result);
                if (!result.empty())
                    textkeys.emplace(key.mTime, std::move(result));
            }
        }
    }

    void readKeyframes(FileView nif, SceneUtil::TextKeyMap& textKeys, const AddTrack& addTrack)
    {
        const Nif::NiSequenceStreamHelper* seq = nullptr;
        const size_t numRoots = nif.numRoots();
        for (size_t i = 0; i < numRoots; ++i)
        {
            const Nif::Record* r = nif.getRoot(i);
            if (r && r->mRecordType == Nif::RC_NiSequenceStreamHelper)
            {
                seq = static_cast<const Nif::NiSequenceStreamHelper*>(r);
                break;
            }
        }

        if (!seq)
        {
            Log(Debug::Warning) << "NIFFile Warning: Found no NiSequenceStreamHelper root record. File: "
                                << nif.getFilename();
            return;
        }

        Nif::ExtraList extraList = seq->getExtraList();
        if (extraList.empty() || extraList[0].empty())
        {
            Log(Debug::Warning) << "NIFFile Warning: NiSequenceStreamHelper has no text keys. File: "
                                << nif.getFilename();
            return;
        }

        if (extraList[0]->mRecordType != Nif::RC_NiTextKeyExtraData)
        {
            Log(Debug::Warning) << "NIFFile Warning: First extra data was not a NiTextKeyExtraData, but a "
                                << std::string_view(extraList[0]->mRecordName) << ". File: " << nif.getFilename();
            return;
        }

        auto textKeyExtraData = static_cast<const Nif::NiTextKeyExtraData*>(extraList[0].getPtr());
        extractTextKeys(textKeyExtraData, textKeys);

        Nif::NiTimeControllerPtr ctrl = seq->mController;
        for (size_t i = 1; i < extraList.size() && !ctrl.empty(); i++, (ctrl = ctrl->mNext))
        {
            Nif::ExtraPtr extra = extraList[i];
            if (extra.empty())
                continue;

            if (extra->mRecordType != Nif::RC_NiStringExtraData
                || ctrl->mRecordType != Nif::RC_NiKeyframeController)
            {
                Log(Debug::Warning) << "NIFFile Warning: Unexpected extra data " << extra->mRecordName
                                    << " with controller " << ctrl->mRecordName << ". File: " << nif.getFilename();
                continue;
            }

            // Vanilla seems to ignore the "active" flag for NiKeyframeController,
            // so we don't want to skip inactive controllers here.

            const Nif::NiStringExtraData* strdata = static_cast<const Nif::NiStringExtraData*>(extra.getPtr());
            const Nif::NiKeyframeController* key = static_cast<const Nif::NiKeyframeController*>(ctrl.getPtr());

            if (key->mData.empty() && key->mInterpolator.empty())
                continue;

            if (!key->mInterpolator.empty() && key->mInterpolator->mRecordType != Nif::RC_NiTransformInterpolator
                && key->mInterpolator->mRecordType != RC_NiPathInterpolator)
            {
                Log(Debug::Error) << "Unsupported interpolator type for NiKeyframeController " << key->mRecordIndex
                                  << " in " << nif.getFilename();
                continue;
            }

            if (!addTrack(strdata->mData, key))
                Log(Debug::Verbose) << "Controller " << strdata->mData << " present more than once in "
                                    << nif.getFilename() << ", ignoring later version";
        }
    }

    ControllerTime::ControllerTime(const Nif::NiTimeController* ctrl)
        : mFrequency(ctrl->mFrequency)
        , mPhase(ctrl->mPhase)
        , mStartTime(ctrl->mTimeStart)
        , mStopTime(ctrl->mTimeStop)
        , mExtrapolationMode(ctrl->extrapolationMode())
    {
    }

    float ControllerTime::calculate(float value) const
    {
        float time = mFrequency * value + mPhase;
        if (time >= mStartTime && time <= mStopTime)
            return time;
        switch (mExtrapolationMode)
        {
            case Nif::NiTimeController::ExtrapolationMode::Cycle:
            {
                float delta = mStopTime - mStartTime;
                if (delta <= 0)
                    return mStartTime;
                float cycles = (time - mStartTime) / delta;
                float remainder = (cycles - std::floor(cycles)) * delta;
                return mStartTime + remainder;
            }
            case Nif::NiTimeController::ExtrapolationMode::Reverse:
            {
                float delta = mStopTime - mStartTime;
                if (delta <= 0)
                    return mStartTime;

                float cycles = (time - mStartTime) / delta;
                float remainder = (cycles - std::floor(cycles)) * delta;

                // Even number of cycles?
                if ((static_cast<int>(std::fabs(std::floor(cycles))) % 2) == 0)
                    return mStartTime + remainder;

                return mStopTime - remainder;
            }
            case Nif::NiTimeController::ExtrapolationMode::Constant:
            default:
            {
                if (time < mStartTime)
                    return mStartTime;
                if (time > mStopTime)
                    return mStopTime;
                return time;
            }
        }
    }

    float ControllerTime::getMaximum() const
    {
        return mStopTime;
    }

    bool autoPlay(const NIFFile& file)
    {
        bool animated = false;
        for (const auto& record : file.mRecords)
        {
            if (!record)
                continue;
            if (record->mRecordType == RC_BSBehaviorGraphExtraData)
                return false;
            if (record->mRecordType == RC_BSXFlags)
                animated |= (static_cast<const NiIntegerExtraData&>(*record).mData & 1) != 0;
        }
        return animated;
    }

    bool managed(const NiTimeController& controller)
    {
        const auto* interp = dynamic_cast<const NiInterpController*>(&controller);
        return interp && interp->mManagerControlled;
    }

    PathSampler::PathSampler(const NiPathController& path)
        : PathSampler(Vec3Interpolator(path.mPathData.empty() ? nullptr : path.mPathData->mKeyList),
            FloatInterpolator(path.mPercentData.empty() ? nullptr : path.mPercentData->mKeyList), path.mPathFlags,
            path.mFollowAxis, path.mMaxBankAngle * path.mBankDirection)
    {
    }

    PathSampler::PathSampler(const NiPathInterpolator& path)
        : PathSampler(Vec3Interpolator(path.mPathData.empty() ? nullptr : path.mPathData->mKeyList),
            FloatInterpolator(path.mPercentData.empty() ? nullptr : path.mPercentData->mKeyList), path.mFlags,
            path.mFollowAxis, path.mMaxBankAngle * path.mBankDirection)
    {
    }

    PathSampler::PathSampler(
        Vec3Interpolator path, FloatInterpolator percent, unsigned flags, unsigned axis, float bank)
        : mPath(std::move(path))
        , mPercent(std::move(percent))
        , mFlags(flags)
        , mAxis(axis)
        , mBank(bank)
    {
        if (mPath.empty())
            return;
        // Cache a normalized-time arc length table once, never in the frame loop.
        constexpr int segments = 512;
        if (mFlags & NiPathController::Flag_ConstVelocity)
        {
            mLengths.resize(segments + 1);
            auto previous = point(0);
            for (int i = 1; i <= segments; ++i)
            {
                const auto current = point(float(i) / segments);
                mLengths[i] = mLengths[i - 1] + glm::distance(previous, current);
                previous = current;
            }
        }
        if ((mFlags & NiPathController::Flag_Bank) && bank != 0)
            for (int i = 0; i <= segments; ++i)
                mMaxTurn = std::max(mMaxTurn, turn(float(i) / segments));
    }

    float PathSampler::wrap(float t) const
    {
        if (mFlags & NiPathController::Flag_OpenCurve)
            return std::clamp(t, 0.f, 1.f);
        return t >= 0 && t <= 1 ? t : t - std::floor(t);
    }

    glm::vec3 PathSampler::point(float t) const
    {
        return Misc::Convert::toGlm(mPath.interpKey(t));
    }

    glm::vec3 PathSampler::tangent(float t) const
    {
        const auto v = point(std::min(1.f, t + .0005f)) - point(std::max(0.f, t - .0005f));
        return glm::length(v) > 1e-9f ? glm::normalize(v) : glm::vec3(0);
    }

    float PathSampler::turn(float t) const
    {
        return glm::distance(tangent(wrap(t - .05f)), tangent(wrap(t + .05f)));
    }

    Render::KeyTransform PathSampler::sample(float time) const
    {
        Render::KeyTransform result;
        if (mPath.empty() || mPercent.empty())
            return result;
        float u = wrap(mPercent.interpKey(time));
        if (!mLengths.empty() && mLengths.back() > 0)
        {
            const float s = u * mLengths.back();
            auto hi = std::lower_bound(mLengths.begin() + 1, mLengths.end(), s);
            if (hi != mLengths.end())
            {
                const float length = *hi - *(hi - 1);
                const float fraction = length > 0 ? (s - *(hi - 1)) / length : 0.f;
                u = (float(hi - mLengths.begin() - 1) + fraction) / float(mLengths.size() - 1);
            }
        }
        result.mTranslation = point(u);
        if (!(mFlags & NiPathController::Flag_Follow))
            return result;
        auto forward = tangent(u);
        if (glm::length(forward) < .5f)
            return result;
        glm::vec3 side(0);
        if (mFlags & NiPathController::Flag_AllowFlip)
        {
            const float mid = std::clamp(u, .01f, .99f);
            const auto a = point(mid) - point(mid - .01f);
            const auto b = point(mid + .01f) - point(mid);
            side = a - b - forward * glm::dot(a - b, forward);
            if (glm::length(side) <= .0001f * (glm::length(a) + glm::length(b)))
                side = glm::vec3(0);
        }
        if (glm::length(side) < 1e-8f)
            side = glm::cross(glm::vec3(0, 0, 1), forward);
        if (glm::length(side) < 1e-8f)
            side = glm::vec3(0, 1, 0);
        side = glm::normalize(side);
        if (mMaxTurn > .001f)
            side = glm::angleAxis(-mBank * std::min(1.f, turn(u) / mMaxTurn), forward) * side;
        if (mFlags & NiPathController::Flag_FlipFollowAxis)
        {
            forward = -forward;
            side = -side;
        }
        const auto up = glm::cross(forward, side);
        const auto basis = mAxis == 1 ? glm::mat3(-side, forward, up)
            : mAxis == 2              ? glm::mat3(-up, side, forward)
                                      : glm::mat3(forward, side, up);
        result.mRotation = glm::quat_cast(glm::dmat3(basis));
        return result;
    }

    TransformTrack::TransformTrack(const Nif::NiKeyframeController* keyctrl)
    {
        if (!keyctrl->mInterpolator.empty())
        {
            if (keyctrl->mInterpolator->mRecordType == RC_NiPathInterpolator)
                mPath.emplace(static_cast<const NiPathInterpolator&>(keyctrl->mInterpolator.get()));
            if (keyctrl->mInterpolator->mRecordType == Nif::RC_NiTransformInterpolator)
            {
                const Nif::NiTransformInterpolator* interp
                    = static_cast<const Nif::NiTransformInterpolator*>(keyctrl->mInterpolator.getPtr());
                const Nif::NiQuatTransform& defaultTransform = interp->mDefaultValue;
                if (!interp->mData.empty())
                {
                    mRotations = QuaternionInterpolator(interp->mData->mRotations, defaultTransform.mRotation);
                    mXRotations = FloatInterpolator(interp->mData->mXRotations);
                    mYRotations = FloatInterpolator(interp->mData->mYRotations);
                    mZRotations = FloatInterpolator(interp->mData->mZRotations);
                    mTranslations = Vec3Interpolator(interp->mData->mTranslations, defaultTransform.mTranslation);
                    mScales = FloatInterpolator(interp->mData->mScales, defaultTransform.mScale);

                    mAxisOrder = interp->mData->mAxisOrder;
                }
                else
                {
                    mRotations = QuaternionInterpolator(Nif::QuaternionKeyMapPtr(), defaultTransform.mRotation);
                    mTranslations = Vec3Interpolator(Nif::Vector3KeyMapPtr(), defaultTransform.mTranslation);
                    mScales = FloatInterpolator(Nif::FloatKeyMapPtr(), defaultTransform.mScale);
                }
            }
        }
        else if (!keyctrl->mData.empty())
            setKeys(keyctrl->mData.getPtr());
    }

    TransformTrack::TransformTrack(const Nif::NiKeyframeData& data)
    {
        setKeys(&data);
    }

    void TransformTrack::setKeys(const Nif::NiKeyframeData* keydata)
    {
        mRotations = QuaternionInterpolator(keydata->mRotations);
        mXRotations = FloatInterpolator(keydata->mXRotations);
        mYRotations = FloatInterpolator(keydata->mYRotations);
        mZRotations = FloatInterpolator(keydata->mZRotations);
        mTranslations = Vec3Interpolator(keydata->mTranslations);
        mScales = FloatInterpolator(keydata->mScales, 1.f);

        mAxisOrder = keydata->mAxisOrder;
    }

    glm::dquat TransformTrack::getXYZRotation(float time) const
    {
        float xrot = 0, yrot = 0, zrot = 0;
        if (!mXRotations.empty())
            xrot = mXRotations.interpKey(time);
        if (!mYRotations.empty())
            yrot = mYRotations.interpKey(time);
        if (!mZRotations.empty())
            zrot = mZRotations.interpKey(time);
        const auto xr = glm::angleAxis(double(xrot), glm::dvec3(1, 0, 0));
        const auto yr = glm::angleAxis(double(yrot), glm::dvec3(0, 1, 0));
        const auto zr = glm::angleAxis(double(zrot), glm::dvec3(0, 0, 1));
        switch (mAxisOrder)
        {
            case Nif::NiKeyframeData::AxisOrder::Order_XYZ:
                return zr * yr * xr;
            case Nif::NiKeyframeData::AxisOrder::Order_XZY:
                return yr * zr * xr;
            case Nif::NiKeyframeData::AxisOrder::Order_YZX:
                return xr * zr * yr;
            case Nif::NiKeyframeData::AxisOrder::Order_YXZ:
                return zr * xr * yr;
            case Nif::NiKeyframeData::AxisOrder::Order_ZXY:
                return yr * xr * zr;
            case Nif::NiKeyframeData::AxisOrder::Order_ZYX:
                return xr * yr * zr;
            case Nif::NiKeyframeData::AxisOrder::Order_XYX:
                return xr * yr * xr;
            case Nif::NiKeyframeData::AxisOrder::Order_YZY:
                return yr * zr * yr;
            case Nif::NiKeyframeData::AxisOrder::Order_ZXZ:
                return zr * xr * zr;
        }
        return zr * yr * xr;
    }

    Misc::Vec3f TransformTrack::getTranslation(float time) const
    {
        if (mPath)
        {
            const auto value = mPath->sample(time).mTranslation.value_or(glm::vec3(0));
            return Misc::Vec3f(value.x, value.y, value.z);
        }
        if (!mTranslations.empty())
            return mTranslations.interpKey(time);
        return Misc::Vec3f();
    }

    Render::KeyTransform TransformTrack::sample(float time) const
    {
        if (mPath)
            return mPath->sample(time);
        Render::KeyTransform out;
        if (!mRotations.empty())
            out.mRotation = mRotations.interpKey(time);
        else if (!mXRotations.empty() || !mYRotations.empty() || !mZRotations.empty())
            out.mRotation = getXYZRotation(time);
        if (!mTranslations.empty())
            out.mTranslation = Misc::Convert::toGlm(mTranslations.interpKey(time));
        if (!mScales.empty())
            out.mScale = mScales.interpKey(time);

        return out;
    }

    std::vector<Render::Joint> describeSkeleton(const NIFFile& file)
    {
        std::vector<Render::Joint> joints;
        std::set<const NiNode*> visited;
        const auto append = [&](auto&& self, const NiNode& node, size_t parent) -> void {
            if (!visited.insert(&node).second)
                return;
            const size_t index = joints.size();
            joints.push_back({ node.mName, parent, node.mTransform.matrix() });
            for (const auto& child : node.mChildren)
                if (!child.empty())
                    if (const auto* bone = dynamic_cast<const NiNode*>(child.getPtr()))
                        self(self, *bone, index);
        };
        for (const auto* root : file.mRoots)
            if (const auto* bone = dynamic_cast<const NiNode*>(root))
                append(append, *bone, Render::NoParent);
        return joints;
    }

    // Evaluate the four active control points of a clamped cubic KF track.
    template <std::size_t N>
    bool sampleSpline(const Nif::NiBSplineCompTransformInterpolator& spline, float time, uint32_t handle, float offset,
        float range, std::array<float, N>& result)
    {
        if (spline.mBasisData.empty() || spline.mSplineData.empty() || !(spline.mStopTime > spline.mStartTime))
            return false;
        const auto count = spline.mBasisData->mNumControlPoints;
        const auto& data = spline.mSplineData->mCompactControlPoints;
        if (count < 4 || handle >= data.size() || count > (data.size() - handle) / N)
            return false;
        const float end = static_cast<float>(count - 3);
        const float t = std::clamp((time - spline.mStartTime) / (spline.mStopTime - spline.mStartTime), 0.f, 1.f) * end;
        if (!std::isfinite(t))
            return false;
        const auto base = std::min(static_cast<unsigned>(t), count - 4);
        std::array<std::array<float, N>, 4> p;
        for (unsigned j = 0; j < 4; ++j)
            for (size_t k = 0; k < N; ++k)
                p[j][k] = offset + range * (data[handle + (base + j) * N + k] / 32767.f);
        for (unsigned r = 1; r <= 3; ++r)
            for (unsigned j = 3; j >= r; --j)
            {
                const float lo = std::max(0.f, static_cast<float>(base + j) - 3.f);
                const float hi = std::min(end, static_cast<float>(base + j + 1 - r));
                for (size_t k = 0; k < N; ++k)
                    p[j][k] = std::lerp(p[j - 1][k], p[j][k], (t - lo) / (hi - lo));
            }
        result = p[3];
        return true;
    }

    void ActorClip::load(Nif::NIFFilePtr file)
    {
        mTracks.clear();
        mFile = std::move(file);
        for (const auto& record : mFile->mRecords)
        {
            const auto* sequence = dynamic_cast<const Nif::NiControllerSequence*>(record.get());
            if (!sequence || !(sequence->mStopTime > sequence->mStartTime))
                continue;
            mStart = sequence->mStartTime;
            mDuration = sequence->mStopTime - mStart;
            for (const auto& block : sequence->mControlledBlocks)
            {
                if (block.mInterpolator.empty())
                    continue;
                const auto* channel = dynamic_cast<const Nif::NiTransformInterpolator*>(block.mInterpolator.getPtr());
                const auto* spline
                    = dynamic_cast<const Nif::NiBSplineCompTransformInterpolator*>(block.mInterpolator.getPtr());
                if (!channel && !spline)
                    continue;
                auto name = block.mNodeName;
                if (!block.mStringPalette.empty())
                {
                    const auto& palette = block.mStringPalette->mPalette;
                    const auto offset = block.mNodeNameOffset;
                    if (offset >= palette.size())
                        continue;
                    name = palette.substr(offset, palette.find('\0', offset) - offset);
                }
                auto& track = mTracks[Misc::StringUtils::lowerCase(name)];
                if (spline)
                {
                    track.mBase = spline->mValue;
                    track.mSpline = spline;
                    continue;
                }
                track.mBase = channel->mDefaultValue;
                if (!channel->mData.empty())
                    track.mKeys.emplace(*channel->mData.getPtr());
            }
            break;
        }
    }

    glm::mat4 ActorClip::sample(const Channel& channel, float time, glm::mat4 matrix) const
    {
        const float sample = mStart + std::fmod(time, mDuration);
        auto transform = channel.mBase;
        if (const auto* spline = channel.mSpline)
        {
            std::array<float, 3> pos;
            std::array<float, 4> q;
            if (sampleSpline(*spline, sample, spline->mTranslationHandle, spline->mTranslationOffset,
                    spline->mTranslationHalfRange, pos))
                transform.mTranslation.set(pos[0], pos[1], pos[2]);
            if (sampleSpline(
                    *spline, sample, spline->mRotationHandle, spline->mRotationOffset, spline->mRotationHalfRange, q))
            {
                glm::dquat rotation(q[0], q[1], q[2], q[3]);
                if (glm::dot(rotation, rotation) > 0)
                    transform.mRotation = glm::normalize(rotation);
            }
        }
        else if (channel.mKeys)
        {
            const auto keys = channel.mKeys->sample(sample);
            if (keys.mRotation)
                transform.mRotation = *keys.mRotation;
            if (keys.mTranslation)
                transform.mTranslation = Misc::Convert::fromGlm(*keys.mTranslation);
        }
        // Missing KF components use a negative float sentinel. Retain the bind component.

        if (std::abs(glm::dot(transform.mRotation, transform.mRotation) - 1) < 0.01)
        {
            const auto rotation = glm::mat3_cast(glm::normalize(transform.mRotation));
            for (int i = 0; i < 3; ++i)
                matrix[i] = glm::vec4(rotation[i], 0.f);
        }
        if (transform.mTranslation.length2() < 1e8f)
            matrix[3] = glm::vec4(Misc::Convert::toGlm(transform.mTranslation), 1.f);
        return matrix;
    }
}
