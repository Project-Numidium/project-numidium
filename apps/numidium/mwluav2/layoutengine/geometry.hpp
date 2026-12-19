#ifndef NUMIDIUM_MWLUAV2_LAYOUTENGINE_GEOMETRY_HPP
#define NUMIDIUM_MWLUAV2_LAYOUTENGINE_GEOMETRY_HPP

#include <algorithm>
#include <cmath>
#include <limits>

namespace LuaV2
{
    struct LayoutSize
    {
        int mWidth = 0;
        int mHeight = 0;

        bool operator==(const LayoutSize&) const = default;
    };

    struct LayoutRect
    {
        int mLeft = 0;
        int mTop = 0;
        int mWidth = 0;
        int mHeight = 0;

        LayoutSize size() const { return { mWidth, mHeight }; }
        bool operator==(const LayoutRect&) const = default;
    };

    struct LayoutAxis
    {
        double mScale = 0;
        int mOffset = 0;

        template <class T>
        int resolve(int parentSize) const
        {
            const double pixels = std::round(mScale * parentSize + mOffset);
            return static_cast<int>(std::clamp(pixels, static_cast<double>(std::numeric_limits<T>::min()),
                static_cast<double>(std::numeric_limits<T>::max())));
        }

        bool operator==(const LayoutAxis&) const = default;
    };

    struct LayoutVector
    {
        LayoutAxis mX;
        LayoutAxis mY;

        bool operator==(const LayoutVector&) const = default;
    };

    struct Insets
    {
        int mLeft = 0;
        int mTop = 0;
        int mRight = 0;
        int mBottom = 0;

        LayoutRect inset(const LayoutSize& size) const
        {
            const int left = std::min(mLeft, size.mWidth);
            const int top = std::min(mTop, size.mHeight);
            return { left, top, std::max(0, size.mWidth - left - mRight), std::max(0, size.mHeight - top - mBottom) };
        }

        bool operator==(const Insets&) const = default;
    };
}

#endif
