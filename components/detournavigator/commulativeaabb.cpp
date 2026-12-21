#include "commulativeaabb.hpp"


namespace DetourNavigator
{
    CommulativeAabb::CommulativeAabb(std::size_t lastChangeRevision, const osg::BoundingBoxd& aabb)
        : mLastChangeRevision(lastChangeRevision)
        , mAabb(aabb)
    {
    }

    bool CommulativeAabb::update(std::size_t lastChangeRevision, const osg::BoundingBoxd& aabb)
    {
        if (mLastChangeRevision != lastChangeRevision)
        {
            mLastChangeRevision = lastChangeRevision;
            mAabb = aabb;
            return true;
        }
        const osg::BoundingBoxd currentAabb = mAabb;
        mAabb.expandBy(aabb);
        return currentAabb != mAabb;
    }
}
