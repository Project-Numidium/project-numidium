#include "commulativeaabb.hpp"
#include <components/misc/bounds.hpp>

namespace DetourNavigator
{
    CommulativeAabb::CommulativeAabb(std::size_t lastChangeRevision, const Misc::Boundsd& aabb)
        : mLastChangeRevision(lastChangeRevision)
        , mAabb(aabb)
    {
    }

    bool CommulativeAabb::update(std::size_t lastChangeRevision, const Misc::Boundsd& aabb)
    {
        if (mLastChangeRevision != lastChangeRevision)
        {
            mLastChangeRevision = lastChangeRevision;
            mAabb = aabb;
            return true;
        }
        const Misc::Boundsd currentAabb = mAabb;
        mAabb.expandBy(aabb);
        return currentAabb != mAabb;
    }
}
