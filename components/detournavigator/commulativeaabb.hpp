#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_COMMULATIVEAABB_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_COMMULATIVEAABB_H

#include <components/misc/bounds.hpp>
#include <cstddef>

namespace DetourNavigator
{
    class CommulativeAabb
    {
    public:
        explicit CommulativeAabb(std::size_t lastChangeRevision, const Misc::Boundsd& aabb);

        bool update(std::size_t lastChangeRevision, const Misc::Boundsd& aabb);

    private:
        std::size_t mLastChangeRevision;
        Misc::Boundsd mAabb;
    };
}

#endif
