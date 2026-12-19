#include "layoutnode.hpp"

namespace LuaV2
{
    LayoutSize LayoutNode::preferredSize(const LayoutSize& parent, bool parentFitsWidth, bool parentFitsHeight) const
    {
        const bool fitWidth = mFitWidthToContent || (parentFitsWidth && mSize.mX.mScale != 0);
        const bool fitHeight = mFitHeightToContent || (parentFitsHeight && mSize.mY.mScale != 0);
        LayoutSize size{ mSize.mX.resolve<unsigned short>(parentFitsWidth ? 0 : parent.mWidth),
            mSize.mY.resolve<unsigned short>(parentFitsHeight ? 0 : parent.mHeight) };
        if (fitWidth || fitHeight)
        {
            // Measure wrapped text against the inner width, before adding padding to its preferred size.
            const int width = fitWidth ? mLayoutItem.mWidth.mMax.value_or(65535) : size.mWidth;
            const int bound = parentFitsWidth ? std::min(width, parent.mWidth) : width;
            const auto available = mPadding.inset({ mLayoutItem.mWidth.clamp(bound),
                mLayoutItem.mHeight.clamp(size.mHeight) }).size();
            auto measured = measureContent(available, fitWidth, fitHeight);
            measured.mWidth = std::clamp(measured.mWidth + mPadding.mLeft + mPadding.mRight, 0, 65535);
            measured.mHeight = std::clamp(measured.mHeight + mPadding.mTop + mPadding.mBottom, 0, 65535);
            if (fitWidth)
                size.mWidth = mFitWidthToContent ? measured.mWidth : std::max(size.mWidth, measured.mWidth);
            if (fitHeight)
                size.mHeight = mFitHeightToContent ? measured.mHeight : std::max(size.mHeight, measured.mHeight);
        }
        double width = size.mWidth;
        double height = size.mHeight;
        mLayoutItem.constrain(width, height);
        return { static_cast<int>(std::round(width)), static_cast<int>(std::round(height)) };
    }

    // A grid track or flex sibling can change the line count after the initial measurement.
    bool LayoutNode::reflow(std::span<LayoutItem> items, std::span<const LayoutRect> slots, bool measuring) const
    {
        bool changed = false;
        std::size_t index = 0;
        for (std::size_t i = 0; i < childCount(); ++i)
        {
            const auto& child = childAt(i);
            if (!child.mVisible || (measuring && !child.mContributesToContentSize))
                continue;
            auto& item = items[index];
            const auto& slot = slots[index++];
            if (!child.mTextWrapped || !child.mFitHeightToContent || slot.mWidth == item.mPreferred.mWidth
                || item.mAspect.mRatio)
                continue;
            const auto& padding = child.mPadding;
            const auto text = child.wrappedSize(padding.inset(slot.size()).mWidth);
            const int height = item.mHeight.clamp(text.mHeight + padding.mTop + padding.mBottom);
            if (height != item.mPreferred.mHeight)
            {
                item.mPreferred.mHeight = height;
                changed = true;
            }
        }
        return changed;
    }

    LayoutSize LayoutNode::measureContent(const LayoutSize& available, bool fitWidth, bool fitHeight) const
    {
        const bool managed = !std::holds_alternative<std::monostate>(mLayout);
        auto measured = mTextWrapped ? wrappedSize(available.mWidth) : naturalSize();
        std::vector<LayoutItem> items;
        const auto count = childCount();
        bool needsReflow = false;
        if (managed)
            items.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& child = childAt(i);
            if (!child.mVisible || !child.mContributesToContentSize)
                continue;
            const auto size = child.preferredSize(available, fitWidth, fitHeight);
            if (managed)
            {
                items.emplace_back(child.mLayoutItem).mPreferred = size;
                needsReflow |= child.mTextWrapped && child.mFitHeightToContent;
                continue;
            }
            // Relative offsets resolve after the fitted axis has a size.
            const int x = child.mPosition.mX.resolve<short>(fitWidth ? 0 : available.mWidth);
            const int y = child.mPosition.mY.resolve<short>(fitHeight ? 0 : available.mHeight);
            measured.mWidth = std::max(measured.mWidth, x + size.mWidth);
            measured.mHeight = std::max(measured.mHeight, y + size.mHeight);
        }
        if (managed)
        {
            if (needsReflow && fitHeight && !fitWidth)
                reflow(items, arrange(mLayout, available, items), true);
            return measureLayout(mLayout, available, fitWidth, fitHeight, items);
        }
        return measured;
    }

    ChildLayout LayoutNode::layoutChildren(const LayoutSize& size) const
    {
        ChildLayout result{ mPadding.inset(size), {} };
        if (std::holds_alternative<std::monostate>(mLayout))
            return result;
        const auto available = result.mContent.size();
        std::vector<LayoutItem> items;
        const auto count = childCount();
        items.reserve(count);
        bool needsReflow = false;
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& child = childAt(i);
            if (!child.mVisible)
                continue;
            items.emplace_back(child.mLayoutItem).mPreferred = child.preferredSize(available);
            needsReflow |= child.mTextWrapped && child.mFitHeightToContent;
        }
        result.mSlots = arrange(mLayout, available, items);
        if (needsReflow && reflow(items, result.mSlots, false))
            result.mSlots = arrange(mLayout, available, items);
        return result;
    }

    LayoutRect ChildLayout::bounds(const LayoutNode& child, std::size_t visibleIndex) const
    {
        if (child.mVisible && !mSlots.empty())
        {
            auto slot = mSlots.at(visibleIndex);
            slot.mLeft += mContent.mLeft;
            slot.mTop += mContent.mTop;
            return slot;
        }
        const auto size = child.preferredSize(mContent.size());
        return { mContent.mLeft + child.mPosition.mX.resolve<short>(mContent.mWidth),
            mContent.mTop + child.mPosition.mY.resolve<short>(mContent.mHeight), size.mWidth, size.mHeight };
    }
}
