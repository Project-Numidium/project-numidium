#include "skeleton.hpp"

#include <components/misc/convert.hpp>

namespace SceneUtil
{
    Skeleton::Skeleton()
        : mActive(Active)
        , mLastFrameNumber(0)
        , mLastCullFrameNumber(0)
    {
    }

    Skeleton::Skeleton(const Skeleton& copy, const osg::CopyOp& copyop)
        : osg::Group(copy, copyop)
        , mActive(copy.mActive)
        , mLastFrameNumber(0)
        , mLastCullFrameNumber(0)
    {
    }

    void Skeleton::setBindings(std::weak_ptr<ActorBindings> bindings)
    {
        mBindings = std::move(bindings);
        markDirty();
    }

    std::uint64_t Skeleton::revision()
    {
        if (auto scene = mBindings.lock(); scene && scene->revision() != mSceneRevision)
        {
            mSceneRevision = scene->revision();
            markDirty();
        }
        return mRevision;
    }

    size_t Skeleton::bind(std::string_view name)
    {
        if (mDirty)
        {
            if (auto bindings = mBindings.lock())
                mJoints = bindings->joints();
            else
                mJoints = indexJoints(*this);
            mPose.reset(mJoints.mRig);
            mDirty = false;
        }
        return mPose.bind(mJoints.mRig, name);
    }

    void Skeleton::updateBoneMatrices(unsigned int traversalNumber)
    {
        mLastFrameNumber = traversalNumber;
        if (mDirty)
            return;
        const auto bindings = mBindings.lock();
        mPose.update(mJoints.mRig, traversalNumber, [&](size_t i) {
            if (bindings && !mJoints.mIndices.empty())
                return glm::mat4(bindings->scene().local(mJoints.mIndices[i]));
            return Misc::Convert::toGlm(osg::Matrixf(mJoints.mSources[i]->getMatrix()));
        });
    }

    void Skeleton::setActive(ActiveType active)
    {
        mActive = active;
    }

    bool Skeleton::getActive() const
    {
        return mActive != Inactive;
    }

    void Skeleton::markDirty()
    {
        mLastFrameNumber = 0;
        ++mRevision;
        mDirty = true;
    }

    bool Skeleton::shouldUpdate(unsigned frame) const
    {
        return !mLastFrameNumber || mActive == Active || (mActive == SemiActive && mLastCullFrameNumber + 3 > frame);
    }

    void Skeleton::traverse(osg::NodeVisitor& nv)
    {
        if (nv.getVisitorType() == osg::NodeVisitor::UPDATE_VISITOR && !shouldUpdate(nv.getTraversalNumber()))
            return;
        osg::Group::traverse(nv);
    }

    void Skeleton::childInserted(unsigned int)
    {
        markDirty();
    }

    void Skeleton::childRemoved(unsigned int, unsigned int)
    {
        markDirty();
    }
}
