#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_COMMULATIVEAABB_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_COMMULATIVEAABB_H

#include <osg/BoundingBox>

#include <cstddef>

namespace DetourNavigator
{
    class CommulativeAabb
    {
    public:
        explicit CommulativeAabb(std::size_t lastChangeRevision, const osg::BoundingBoxd& aabb);

        bool update(std::size_t lastChangeRevision, const osg::BoundingBoxd& aabb);

    private:
        std::size_t mLastChangeRevision;
        osg::BoundingBoxd mAabb;
    };
}

#endif
