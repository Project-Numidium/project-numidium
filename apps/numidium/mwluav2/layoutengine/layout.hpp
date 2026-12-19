#ifndef NUMIDIUM_MWLUAV2_LAYOUTENGINE_LAYOUT_HPP
#define NUMIDIUM_MWLUAV2_LAYOUTENGINE_LAYOUT_HPP

#include <optional>
#include <span>
#include <variant>
#include <vector>

#include "../enums/layoutenums.hpp"
#include "geometry.hpp"

namespace LuaV2
{
    struct GridTrack
    {
        TrackKind mKind = TrackKind::Auto;
        double mValue = 0;
    };

    struct FlexLayout
    {
        FlexDirection mDirection = FlexDirection::Row;
        Alignment mAlignItems = Alignment::Start;
        Alignment mAlignContent = Alignment::Start;
        Justification mJustifyContent = Justification::Start;
        int mGap = 0;
        bool mWrap = false;
    };

    struct GridLayout
    {
        std::vector<GridTrack> mColumns{ { TrackKind::Fraction, 1 } };
        std::vector<GridTrack> mRows;
        Alignment mAlignItems = Alignment::Stretch;
        Alignment mJustifyItems = Alignment::Stretch;
        int mColumnGap = 0;
        int mRowGap = 0;
    };

    using ContainerLayout = std::variant<std::monostate, FlexLayout, GridLayout>;

    struct AspectConstraint
    {
        std::optional<double> mRatio;
        DominantAxis mAxis = DominantAxis::X;

        void apply(double& width, double& height) const;
    };

    struct SizeLimits
    {
        std::optional<int> mMin;
        std::optional<int> mMax;

        int clamp(int value) const { return std::clamp(value, mMin.value_or(0), mMax.value_or(65535)); }
    };

    struct LayoutItem
    {
        LayoutSize mPreferred;
        AspectConstraint mAspect;
        double mFlexGrow = 0;
        double mFlexShrink = 1;
        std::optional<Alignment> mFlexAlignSelf;
        std::optional<Alignment> mGridAlignSelf;
        std::optional<Alignment> mGridJustifySelf;
        std::optional<int> mGridColumn;
        std::optional<int> mGridRow;
        SizeLimits mWidth;
        SizeLimits mHeight;

        void constrain(double& width, double& height) const;
    };

    // Output coordinates follow the input order.
    std::vector<LayoutRect> arrange(
        const ContainerLayout& layout, const LayoutSize& size, std::span<const LayoutItem> children);

    LayoutSize measureLayout(const ContainerLayout& layout, const LayoutSize& available, bool fitWidth, bool fitHeight,
        std::span<const LayoutItem> children);
}

#endif
