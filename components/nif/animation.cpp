#include "animation.hpp"

#include "node.hpp"
#include <components/misc/strings/lower.hpp>

#include <cmath>
#include <set>

namespace Nif
{
    TransformTrack::TransformTrack(const Nif::NiKeyframeController* keyctrl)
    {
        if (!keyctrl->mInterpolator.empty())
        {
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

    osg::Quat TransformTrack::getXYZRotation(float time) const
    {
        float xrot = 0, yrot = 0, zrot = 0;
        if (!mXRotations.empty())
            xrot = mXRotations.interpKey(time);
        if (!mYRotations.empty())
            yrot = mYRotations.interpKey(time);
        if (!mZRotations.empty())
            zrot = mZRotations.interpKey(time);
        osg::Quat xr(xrot, osg::X_AXIS);
        osg::Quat yr(yrot, osg::Y_AXIS);
        osg::Quat zr(zrot, osg::Z_AXIS);
        switch (mAxisOrder)
        {
            case Nif::NiKeyframeData::AxisOrder::Order_XYZ:
                return xr * yr * zr;
            case Nif::NiKeyframeData::AxisOrder::Order_XZY:
                return xr * zr * yr;
            case Nif::NiKeyframeData::AxisOrder::Order_YZX:
                return yr * zr * xr;
            case Nif::NiKeyframeData::AxisOrder::Order_YXZ:
                return yr * xr * zr;
            case Nif::NiKeyframeData::AxisOrder::Order_ZXY:
                return zr * xr * yr;
            case Nif::NiKeyframeData::AxisOrder::Order_ZYX:
                return zr * yr * xr;
            case Nif::NiKeyframeData::AxisOrder::Order_XYX:
                return xr * yr * xr;
            case Nif::NiKeyframeData::AxisOrder::Order_YZY:
                return yr * zr * yr;
            case Nif::NiKeyframeData::AxisOrder::Order_ZXZ:
                return zr * xr * zr;
        }
        return xr * yr * zr;
    }

    osg::Vec3f TransformTrack::getTranslation(float time) const
    {
        if (!mTranslations.empty())
            return mTranslations.interpKey(time);
        return osg::Vec3f();
    }

    Render::KeyTransform TransformTrack::sample(float time) const
    {
        Render::KeyTransform out;
        if (!mRotations.empty())
            out.mRotation = mRotations.interpKey(time);
        else if (!mXRotations.empty() || !mYRotations.empty() || !mZRotations.empty())
            out.mRotation = getXYZRotation(time);
        if (!mTranslations.empty())
            out.mTranslation = mTranslations.interpKey(time);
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
            joints.push_back({ node.mName, parent, node.mTransform.toMatrix() });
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

    osg::Matrixf ActorClip::sample(const Channel& channel, float time, osg::Matrixf matrix) const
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
                osg::Quat rotation(q[1], q[2], q[3], q[0]);
                if (rotation.length2() > 0)
                    transform.mRotation = rotation / rotation.length();
            }
        }
        else if (channel.mKeys)
        {
            const auto keys = channel.mKeys->sample(sample);
            if (keys.mRotation)
                transform.mRotation = *keys.mRotation;
            if (keys.mTranslation)
                transform.mTranslation = *keys.mTranslation;
        }
        // Missing KF components use a negative float sentinel. Retain the bind component.

        if (std::abs(transform.mRotation.length2() - 1) < 0.01)
            matrix.setRotate(transform.mRotation);
        if (transform.mTranslation.length2() < 1e8f)
            matrix.setTrans(transform.mTranslation);
        return matrix;
    }
}
