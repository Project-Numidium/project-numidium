#include <gtest/gtest.h>

#include "apps/openmw/mwluav2/layoutengine/layoutnode.hpp"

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
