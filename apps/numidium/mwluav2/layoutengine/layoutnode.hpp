#ifndef NUMIDIUM_MWLUAV2_LAYOUTENGINE_LAYOUTNODE_HPP
#define NUMIDIUM_MWLUAV2_LAYOUTENGINE_LAYOUTNODE_HPP

#include "layout.hpp"

namespace LuaV2
{
    struct LayoutNode;

    // Managed layouts only assign slots to visible children.
    struct ChildLayout
    {
        LayoutRect mContent;
        std::vector<LayoutRect> mSlots;

        LayoutRect bounds(const LayoutNode& child, std::size_t visibleIndex) const;
    };

    struct LayoutNode
    {
        virtual ~LayoutNode() = default;
        virtual std::size_t childCount() const = 0;
        virtual const LayoutNode& childAt(std::size_t index) const = 0;
        virtual LayoutSize naturalSize() const { return {}; }

        virtual LayoutSize wrappedSize(int /*width*/) const { return naturalSize(); }

        LayoutSize preferredSize(
            const LayoutSize& parent, bool parentFitsWidth = false, bool parentFitsHeight = false) const;
        ChildLayout layoutChildren(const LayoutSize& size) const;

        LayoutVector mPosition;
        LayoutVector mSize{ { 0, 160 }, { 0, 32 } };
        Insets mPadding;
        ContainerLayout mLayout;
        LayoutItem mLayoutItem;
        bool mTextWrapped = false;
        bool mVisible = true;
        bool mFitWidthToContent = false;
        bool mFitHeightToContent = false;
        bool mContributesToContentSize = true;

    private:
        bool reflow(std::span<LayoutItem> items, std::span<const LayoutRect> slots, bool measuring) const;
        LayoutSize measureContent(const LayoutSize& available, bool fitWidth, bool fitHeight) const;
    };
}

#endif
