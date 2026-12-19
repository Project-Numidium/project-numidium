#include <gtest/gtest.h>

#include "apps/numidium/mwluav2/layoutengine/layoutnode.hpp"

namespace LuaV2
{
    namespace
    {
        struct TestNode : LayoutNode
        {
            std::vector<TestNode> mChildren;
            LayoutSize mContent;

            std::size_t childCount() const override { return mChildren.size(); }
            const TestNode& childAt(std::size_t index) const override { return mChildren.at(index); }
            LayoutSize naturalSize() const override { return mContent; }

            LayoutSize wrappedSize(int width) const override
            {
                const int lines = (mContent.mWidth + width - 1) / std::max(1, width);
                return { std::min(width, mContent.mWidth), lines * mContent.mHeight };
            }
        };

        TEST(LuaV2Layout, fitIncludesPaddingAndIgnoresDecoration)
        {
            TestNode panel;
            panel.mFitWidthToContent = panel.mFitHeightToContent = true;
            panel.mPadding = { 2, 3, 4, 5 };
            panel.mChildren.resize(2);
            auto& label = panel.mChildren[0];
            label.mContent = { 54, 16 };
            label.mFitWidthToContent = label.mFitHeightToContent = true;
            label.mPosition = { { 0, 10 }, { 0, 1 } };
            panel.mChildren[1].mContributesToContentSize = false;

            EXPECT_EQ(panel.preferredSize({ 300, 200 }), (LayoutSize{ 70, 25 }));
        }

        TEST(LuaV2Layout, flexSkipsHiddenChildrenAndGrowsIntoRemainingSpace)
        {
            TestNode row;
            row.mLayout.emplace<FlexLayout>().mGap = 4;
            row.mPadding = { 2, 3, 4, 5 };
            row.mChildren.resize(3);
            auto& label = row.mChildren[0];
            label.mSize = { { 0, 20 }, { 1, 0 } };
            row.mChildren[1].mVisible = false;
            auto& field = row.mChildren[2];
            field.mSize = { { 0, 0 }, { 1, 0 } };
            field.mLayoutItem.mFlexGrow = 1;

            const auto layout = row.layoutChildren({ 100, 32 });
            EXPECT_EQ(layout.bounds(label, 0), (LayoutRect{ 2, 3, 20, 24 }));
            EXPECT_EQ(layout.bounds(field, 1), (LayoutRect{ 26, 3, 70, 24 }));
        }

        TEST(LuaV2Layout, gridReservesExplicitCellsBeforeAutomaticPlacement)
        {
            TestNode panel;
            auto& grid = panel.mLayout.emplace<GridLayout>();
            grid.mColumns = { { TrackKind::Pixels, 30 }, { TrackKind::Fraction, 1 } };
            grid.mRows = { { TrackKind::Fraction, 1 } };
            grid.mColumnGap = 5;
            panel.mChildren.resize(2);
            auto& pinned = panel.mChildren[1];
            pinned.mLayoutItem.mGridColumn = 1;
            pinned.mLayoutItem.mGridRow = 1;

            const auto layout = panel.layoutChildren({ 100, 32 });
            EXPECT_EQ(layout.bounds(panel.mChildren[0], 0), (LayoutRect{ 35, 0, 65, 32 }));
            EXPECT_EQ(layout.bounds(pinned, 1), (LayoutRect{ 0, 0, 30, 32 }));
        }

        TEST(LuaV2Layout, limitsIncludePaddingAndApplyAfterContentSizing)
        {
            TestNode label;
            label.mTextWrapped = true;
            label.mFitWidthToContent = label.mFitHeightToContent = true;
            label.mPadding = { 5, 2, 5, 2 };
            label.mContent = { 100, 16 };
            label.mLayoutItem.mWidth = { 40, 60 };
            label.mLayoutItem.mHeight = { 24, 40 };
            EXPECT_EQ(label.preferredSize({}), (LayoutSize{ 60, 36 }));
            label.mContent.mWidth = 20;
            EXPECT_EQ(label.preferredSize({}), (LayoutSize{ 40, 24 }));
            label.mContent.mWidth = 101;
            EXPECT_EQ(label.preferredSize({}), (LayoutSize{ 60, 40 }));
        }

        TEST(LuaV2Layout, flexRedistributesSpaceWhenReachingLimits)
        {
            TestNode row;
            row.mLayout.emplace<FlexLayout>().mAlignItems = Alignment::Stretch;
            row.mChildren.resize(2);
            for (auto& child : row.mChildren)
            {
                child.mSize.mX = { 0, 40 };
                child.mLayoutItem.mFlexGrow = 1;
            }
            auto& first = row.mChildren.front();
            first.mLayoutItem.mWidth = { 35, 50 };
            first.mLayoutItem.mHeight.mMax = 18;

            auto layout = row.layoutChildren({ 120, 30 });
            EXPECT_EQ(layout.mSlots[0], (LayoutRect{ 0, 0, 50, 18 }));
            EXPECT_EQ(layout.mSlots[1], (LayoutRect{ 50, 0, 70, 30 }));
            layout = row.layoutChildren({ 60, 30 });
            EXPECT_EQ(layout.mSlots[0].mWidth, 35);
            EXPECT_EQ(layout.mSlots[1].mWidth, 25);
        }

        TEST(LuaV2Layout, remeasureWrappedHeightAfterFlexAndGridAssignWidths)
        {
            TestNode panel;
            panel.mFitHeightToContent = true;
            panel.mLayout.emplace<FlexLayout>();
            panel.mSize.mX = { 0, 120 };
            panel.mChildren.resize(2);
            auto& label = panel.mChildren.front();
            label.mTextWrapped = true;
            label.mContent = { 120, 16 };
            label.mSize.mX = { 1, 0 };
            label.mFitHeightToContent = true;
            auto& other = panel.mChildren.back();
            other.mSize = { { 0, 60 }, { 0, 12 } };
            other.mLayoutItem.mFlexShrink = 0;
            EXPECT_EQ(panel.preferredSize({}), (LayoutSize{ 120, 32 }));
            EXPECT_EQ(panel.layoutChildren({ 120, 32 }).mSlots[0], (LayoutRect{ 0, 0, 60, 32 }));

            auto& grid = panel.mLayout.emplace<GridLayout>();
            grid.mColumns = { { TrackKind::Fraction, 1 }, { TrackKind::Pixels, 80 } };
            other.mLayoutItem.mWidth.mMax = 65;
            EXPECT_EQ(panel.preferredSize({}), (LayoutSize{ 120, 48 }));
            const auto layout = panel.layoutChildren({ 120, 48 });
            EXPECT_EQ(layout.mSlots[0], (LayoutRect{ 0, 0, 40, 48 }));
            EXPECT_EQ(layout.mSlots[1].mWidth, 65);
        }

        TEST(LuaV2Layout, flexRespectsHeightLimitWhenWidthDrivesAspectRatio)
        {
            TestNode row;
            row.mLayout.emplace<FlexLayout>();
            row.mChildren.resize(2);
            for (auto& child : row.mChildren)
            {
                child.mSize.mX = { 0, 0 };
                child.mLayoutItem.mFlexGrow = 1;
            }
            auto& image = row.mChildren.front();
            image.mLayoutItem.mAspect.mRatio = 2;
            image.mLayoutItem.mHeight.mMax = 20;

            const auto layout = row.layoutChildren({ 120, 60 });
            EXPECT_EQ(layout.mSlots[0], (LayoutRect{ 0, 0, 40, 20 }));
            EXPECT_EQ(layout.mSlots[1].mLeft, 40);
            EXPECT_EQ(layout.mSlots[1].mWidth, 80);
        }

        TEST(LuaV2Layout, aspectRatioUsesPaddedParentSize)
        {
            TestNode panel;
            panel.mPadding = { 10, 20, 10, 20 };
            auto& image = panel.mChildren.emplace_back();
            image.mSize = { { 0.5, 0 }, { 1, 0 } };
            image.mLayoutItem.mAspect.mRatio = 2;
            const auto layout = panel.layoutChildren({ 220, 160 });
            EXPECT_EQ(layout.bounds(image, 0), (LayoutRect{ 10, 20, 100, 50 }));
        }
    }
}
