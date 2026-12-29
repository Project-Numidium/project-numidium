#ifndef NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_HEIGHFIELDSHAPE_H
#define NUMIDIUM_COMPONENTS_DETOURNAVIGATOR_HEIGHFIELDSHAPE_H

#include <components/misc/vector.hpp>
#include <cstddef>
#include <variant>

namespace DetourNavigator
{
    struct HeightfieldPlane
    {
        float mHeight;
    };

    struct HeightfieldSurface
    {
        const float* mHeights;
        std::size_t mSize;
        float mMinHeight;
        float mMaxHeight;
    };

    using HeightfieldShape = std::variant<HeightfieldPlane, HeightfieldSurface>;

    inline Misc::Vec3f getHeightfieldShift(const Misc::Vec2i& position, int size, float minHeight, float maxHeight)
    {
        return { (position.x() + 0.5f) * size, (position.y() + 0.5f) * size, (maxHeight + minHeight) * 0.5f };
    }

    inline Misc::Vec3f getHeightfieldShift(const HeightfieldPlane& v, const Misc::Vec2i& cellPosition, int cellSize)
    {
        return getHeightfieldShift(cellPosition, cellSize, v.mHeight, v.mHeight);
    }

    inline Misc::Vec3f getHeightfieldShift(const HeightfieldSurface& v, const Misc::Vec2i& cellPosition, int cellSize)
    {
        return getHeightfieldShift(cellPosition, cellSize, v.mMinHeight, v.mMaxHeight);
    }

    inline Misc::Vec3f getHeightfieldShift(const HeightfieldShape& v, const Misc::Vec2i& cellPosition, int cellSize)
    {
        return std::visit([&](const auto& w) { return getHeightfieldShift(w, cellPosition, cellSize); }, v);
    }
}

#endif
