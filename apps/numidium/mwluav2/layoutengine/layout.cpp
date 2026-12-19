#include "layout.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <tuple>
#include <utility>

namespace LuaV2
{
    void AspectConstraint::apply(double& width, double& height) const
    {
        if (!mRatio)
            return;
        if (mAxis == DominantAxis::X)
            height = std::min(width / *mRatio, 65535.0);
        else
            width = std::min(height * *mRatio, 65535.0);
    }

    void LayoutItem::constrain(double& width, double& height) const
    {
        const double minWidth = mWidth.mMin.value_or(0);
        const double maxWidth = mWidth.mMax.value_or(65535);
        const double minHeight = mHeight.mMin.value_or(0);
        const double maxHeight = mHeight.mMax.value_or(65535);
        width = std::clamp(width, minWidth, maxWidth);
        height = std::clamp(height, minHeight, maxHeight);
        if (!mAspect.mRatio)
            return;

        mAspect.apply(width, height);
        // Keep the ratio where both ranges allow it. Explicit bounds take priority if they conflict.
        if (height < minHeight || height > maxHeight)
        {
            height = std::clamp(height, minHeight, maxHeight);
            width = std::clamp(height * *mAspect.mRatio, minWidth, maxWidth);
        }
        else if (width < minWidth || width > maxWidth)
        {
            width = std::clamp(width, minWidth, maxWidth);
            height = std::clamp(width / *mAspect.mRatio, minHeight, maxHeight);
        }
    }

    namespace
    {
        struct Axis
        {
            double mPosition;
            double mSize;
        };

        Axis align(Alignment alignment, double available, double preferred)
        {
            switch (alignment)
            {
                case Alignment::Center:
                    return { (available - preferred) / 2, preferred };
                case Alignment::End:
                    return { available - preferred, preferred };
                case Alignment::Stretch:
                    return { 0, available };
                default:
                    return { 0, preferred };
            }
        }

        LayoutRect rectangle(Axis x, Axis y)
        {
            const double left = std::round(x.mPosition);
            const double top = std::round(y.mPosition);
            // Round edges so adjacent items share the same pixel boundary.
            return { static_cast<int>(std::clamp(left, -32768.0, 32767.0)),
                static_cast<int>(std::clamp(top, -32768.0, 32767.0)),
                static_cast<int>(std::clamp(std::round(x.mPosition + x.mSize) - left, 0.0, 65535.0)),
                static_cast<int>(std::clamp(std::round(y.mPosition + y.mSize) - top, 0.0, 65535.0)) };
        }

        Axis justify(Justification justification, double free, double count)
        {
            switch (justification)
            {
                case Justification::Center:
                    return { free / 2, 0 };
                case Justification::End:
                    return { free, 0 };
                case Justification::SpaceBetween:
                    return { 0, count > 1 ? free / (count - 1) : 0 };
                case Justification::SpaceAround:
                    return { free / count / 2, free / count };
                case Justification::SpaceEvenly:
                    return { free / (count + 1), free / (count + 1) };
                default:
                    return { 0, 0 };
            }
        }

        bool flexCanChangeMain(const LayoutItem& item, bool row)
        {
            return !item.mAspect.mRatio || item.mAspect.mAxis == (row ? DominantAxis::X : DominantAxis::Y);
        }

        double flexLimit(const LayoutItem& item, bool row, bool growing)
        {
            const auto& limits = row ? item.mWidth : item.mHeight;
            double main = growing ? limits.mMax.value_or(65535) : limits.mMin.value_or(0);
            // A limit on the other axis can also cap growth through the aspect ratio.
            if (item.mAspect.mRatio)
            {
                double cross = 0;
                if (row)
                    item.constrain(main, cross);
                else
                    item.constrain(cross, main);
            }
            return main;
        }

        void distribute(std::span<double> sizes, std::span<const LayoutItem> items, double free, bool row)
        {
            const bool growing = free > 0;
            const auto weight = [&](std::size_t i) {
                const auto& item = items[i];
                if (!flexCanChangeMain(item, row))
                    return 0.0;
                if (growing)
                    return sizes[i] < flexLimit(item, row, growing) ? item.mFlexGrow : 0.0;
                return sizes[i] > flexLimit(item, row, growing) ? item.mFlexShrink : 0.0;
            };

            // Once a sibling reaches its limit, redistribute the remaining space among the others.
            while (std::abs(free) > 0.000001)
            {
                double largest = 0;
                for (std::size_t i = 0; i < sizes.size(); ++i)
                    largest = std::max(largest, weight(i));
                if (largest == 0)
                    return;

                const auto share = [&](std::size_t i) {
                    const auto& preferred = items[i].mPreferred;
                    const double basis = row ? preferred.mWidth : preferred.mHeight;
                    return weight(i) / largest * (growing ? 1.0 : basis);
                };
                double total = 0;
                for (std::size_t i = 0; i < sizes.size(); ++i)
                    total += share(i);
                if (total == 0)
                    return;

                double used = 0;
                for (std::size_t i = 0; i < sizes.size(); ++i)
                {
                    const double fraction = share(i) / total;
                    if (fraction == 0)
                        continue;
                    const double target = sizes[i] + free * fraction;
                    const double limit = flexLimit(items[i], row, growing);
                    const double next = growing ? std::min(target, limit) : std::max(target, limit);
                    used += next - sizes[i];
                    sizes[i] = next;
                }
                if (std::abs(used) <= 0.000001)
                    return;
                free -= used;
            }
        }

        void arrangeFlexLine(const FlexLayout& layout, double mainSize, Axis track, bool row,
            std::span<const LayoutItem> children, std::span<double> sizes, std::vector<LayoutRect>& result)
        {
            // Resolve cross-dominant items before distributing free space to their siblings.
            for (std::size_t i = 0; i < children.size(); ++i)
            {
                const auto& item = children[i];
                if (flexCanChangeMain(item, row))
                    continue;
                const auto alignment = item.mFlexAlignSelf.value_or(layout.mAlignItems);
                double cross
                    = align(alignment, track.mSize, row ? item.mPreferred.mHeight : item.mPreferred.mWidth).mSize;
                if (row)
                    item.constrain(sizes[i], cross);
                else
                    item.constrain(cross, sizes[i]);
            }
            const double gaps = static_cast<double>(children.size() - 1) * layout.mGap;
            const double free = mainSize - gaps - std::accumulate(sizes.begin(), sizes.end(), 0.0);
            distribute(sizes, children, free, row);

            const double remaining = mainSize - gaps - std::accumulate(sizes.begin(), sizes.end(), 0.0);
            const auto spacing
                = justify(layout.mJustifyContent, std::max(0.0, remaining), static_cast<double>(sizes.size()));
            double cursor = spacing.mPosition;
            for (std::size_t i = 0; i < children.size(); ++i)
            {
                const auto& item = children[i];
                Axis main{ cursor, sizes[i] };
                const auto alignment = item.mFlexAlignSelf.value_or(layout.mAlignItems);
                Axis cross = align(alignment, track.mSize, row ? item.mPreferred.mHeight : item.mPreferred.mWidth);
                const auto& crossLimits = row ? item.mHeight : item.mWidth;
                if (item.mAspect.mRatio || crossLimits.mMin || crossLimits.mMax)
                {
                    if (row)
                        item.constrain(main.mSize, cross.mSize);
                    else
                        item.constrain(cross.mSize, main.mSize);
                    cross = align(
                        alignment == Alignment::Stretch ? Alignment::Start : alignment, track.mSize, cross.mSize);
                }
                cross.mPosition += track.mPosition;
                result.push_back(row ? rectangle(main, cross) : rectangle(cross, main));
                cursor += sizes[i] + layout.mGap + spacing.mSize;
            }
        }

        struct FlexLine
        {
            std::size_t mEnd = 0;
            double mCrossSize = 0;
        };

        std::vector<FlexLine> flexLines(std::span<const LayoutItem> children, bool row, double mainSize, int gap)
        {
            std::vector<FlexLine> lines;
            FlexLine line;
            double occupied = 0;
            for (std::size_t i = 0; i < children.size(); ++i)
            {
                const auto& preferred = children[i].mPreferred;
                const double preferredMain = row ? preferred.mWidth : preferred.mHeight;
                const double preferredCross = row ? preferred.mHeight : preferred.mWidth;
                if (i != 0 && occupied + gap + preferredMain > mainSize)
                {
                    lines.push_back(line);
                    line = {};
                    occupied = 0;
                }
                else if (i != 0)
                    occupied += gap;
                occupied += preferredMain;
                line.mCrossSize = std::max(line.mCrossSize, preferredCross);
                line.mEnd = i + 1;
            }
            lines.push_back(line);
            return lines;
        }

        double flexCrossSize(std::span<const FlexLine> lines, int gap)
        {
            double size = static_cast<double>(lines.size() - 1) * gap;
            for (const auto& track : lines)
                size += track.mCrossSize;
            return size;
        }

        std::vector<LayoutRect> flex(
            const FlexLayout& layout, const LayoutSize& size, std::span<const LayoutItem> children)
        {
            const bool row = layout.mDirection == FlexDirection::Row;
            const double mainSize = row ? size.mWidth : size.mHeight;
            const double crossSize = row ? size.mHeight : size.mWidth;
            std::vector<double> sizes;
            sizes.reserve(children.size());
            for (const auto& item : children)
                sizes.push_back(row ? item.mPreferred.mWidth : item.mPreferred.mHeight);

            std::vector<LayoutRect> result;
            result.reserve(children.size());
            if (!layout.mWrap)
            {
                arrangeFlexLine(layout, mainSize, { 0, crossSize }, row, children, sizes, result);
                return result;
            }

            const auto lines = flexLines(children, row, mainSize, layout.mGap);
            const double totalCross = flexCrossSize(lines, layout.mGap);
            const double freeCross = std::max(0.0, crossSize - totalCross);
            const Axis content = align(layout.mAlignContent, totalCross + freeCross, totalCross);
            const double stretch = (content.mSize - totalCross) / static_cast<double>(lines.size());
            double cursor = content.mPosition;
            std::size_t start = 0;
            for (const auto& track : lines)
            {
                const auto count = track.mEnd - start;
                const double trackSize = track.mCrossSize + stretch;
                arrangeFlexLine(layout, mainSize, { cursor, trackSize }, row, children.subspan(start, count),
                    std::span(sizes).subspan(start, count), result);
                cursor += trackSize + layout.mGap;
                start = track.mEnd;
            }
            return result;
        }

        using Cell = std::pair<std::size_t, std::size_t>; // Row, column.

        std::vector<Cell> place(std::span<const LayoutItem> items, std::size_t& rows, std::size_t& columns)
        {
            std::vector<Cell> cells(items.size());
            std::set<Cell> occupied;
            const auto reserve = [&](std::size_t index, Cell cell) {
                cells[index] = cell;
                occupied.insert(cell);
                rows = std::max(rows, cell.first + 1);
                columns = std::max(columns, cell.second + 1);
            };

            for (std::size_t i = 0; i < items.size(); ++i)
                if (items[i].mGridRow && items[i].mGridColumn)
                    reserve(i, { *items[i].mGridRow - 1, *items[i].mGridColumn - 1 });

            // Place items with an explicit row or column before filling the remaining cells.
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                const auto& item = items[i];
                if (item.mGridRow && !item.mGridColumn)
                {
                    Cell cell{ *item.mGridRow - 1, 0 };
                    while (occupied.contains(cell))
                        ++cell.second;
                    reserve(i, cell);
                }
                else if (item.mGridColumn && !item.mGridRow)
                {
                    Cell cell{ 0, *item.mGridColumn - 1 };
                    while (occupied.contains(cell))
                        ++cell.first;
                    reserve(i, cell);
                }
            }

            std::size_t cursor = 0;
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                if (items[i].mGridRow || items[i].mGridColumn)
                    continue;
                while (occupied.contains({ cursor / columns, cursor % columns }))
                    ++cursor;
                reserve(i, { cursor / columns, cursor % columns });
                ++cursor;
            }
            return cells;
        }

        std::vector<Axis> tracks(
            std::span<const GridTrack> definitions, std::span<const double> preferred, int available, int gap)
        {
            const auto definition
                = [&](std::size_t i) { return i < definitions.size() ? definitions[i] : GridTrack{}; };
            std::vector<Axis> result(preferred.size());
            double remaining = available - static_cast<double>(preferred.size() - 1) * gap;
            double maxFraction = 0;
            for (std::size_t i = 0; i < preferred.size(); ++i)
            {
                const auto track = definition(i);
                if (track.mKind == TrackKind::Fraction)
                    maxFraction = std::max(maxFraction, track.mValue);
                else
                {
                    result[i].mSize = track.mKind == TrackKind::Auto ? preferred[i] : track.mValue;
                    remaining -= result[i].mSize;
                }
            }
            if (maxFraction > 0 && remaining > 0)
            {
                double total = 0;
                for (const auto& track : definitions)
                    if (track.mKind == TrackKind::Fraction)
                        total += track.mValue / maxFraction;
                for (std::size_t i = 0; i < definitions.size(); ++i)
                    if (definitions[i].mKind == TrackKind::Fraction)
                        result[i].mSize = remaining * (definitions[i].mValue / maxFraction) / total;
            }
            double cursor = 0;
            for (auto& track : result)
            {
                track.mPosition = cursor;
                cursor += track.mSize + gap;
            }
            return result;
        }

        struct GridMeasurements
        {
            std::vector<Cell> mCells;
            std::vector<double> mWidths;
            std::vector<double> mHeights;
        };

        GridMeasurements measureGrid(const GridLayout& layout, std::span<const LayoutItem> children)
        {
            std::size_t rows = std::max<std::size_t>(1, layout.mRows.size());
            std::size_t columns = std::max<std::size_t>(1, layout.mColumns.size());
            auto cells = place(children, rows, columns);
            std::vector<double> preferredWidths(columns);
            std::vector<double> preferredHeights(rows);
            for (std::size_t i = 0; i < children.size(); ++i)
            {
                const auto [row, column] = cells[i];
                preferredWidths[column] = std::max(preferredWidths[column], double(children[i].mPreferred.mWidth));
                preferredHeights[row] = std::max(preferredHeights[row], double(children[i].mPreferred.mHeight));
            }
            return { std::move(cells), std::move(preferredWidths), std::move(preferredHeights) };
        }

        std::vector<LayoutRect> grid(
            const GridLayout& layout, const LayoutSize& size, std::span<const LayoutItem> children)
        {
            const auto [cells, widths, heights] = measureGrid(layout, children);
            const auto columnTracks = tracks(layout.mColumns, widths, size.mWidth, layout.mColumnGap);
            const auto rowTracks = tracks(layout.mRows, heights, size.mHeight, layout.mRowGap);
            std::vector<LayoutRect> result;
            result.reserve(children.size());
            for (std::size_t i = 0; i < children.size(); ++i)
            {
                const auto& child = children[i];
                const auto& [row, column] = cells[i];
                const auto& rowTrack = rowTracks[row];
                const auto& colTrack = columnTracks[column];
                const auto justifyItems = child.mGridJustifySelf.value_or(layout.mJustifyItems);
                const auto alignItems = child.mGridAlignSelf.value_or(layout.mAlignItems);
                auto x = align(justifyItems, colTrack.mSize, child.mPreferred.mWidth);
                auto y = align(alignItems, rowTrack.mSize, child.mPreferred.mHeight);
                if (child.mAspect.mRatio || child.mWidth.mMin || child.mWidth.mMax || child.mHeight.mMin
                    || child.mHeight.mMax)
                {
                    child.constrain(x.mSize, y.mSize);
                    x = align(
                        justifyItems == Alignment::Stretch ? Alignment::Start : justifyItems, colTrack.mSize, x.mSize);
                    y = align(
                        alignItems == Alignment::Stretch ? Alignment::Start : alignItems, rowTrack.mSize, y.mSize);
                }
                x.mPosition += colTrack.mPosition;
                y.mPosition += rowTrack.mPosition;
                result.push_back(rectangle(x, y));
            }
            return result;
        }

        int intrinsicPixels(double size)
        {
            return static_cast<int>(std::clamp(std::ceil(size), 0.0, 65535.0));
        }

        int intrinsicTracks(std::span<const GridTrack> definitions, std::span<const double> preferred, int gap)
        {
            double fixed = static_cast<double>(preferred.size() - 1) * gap;
            double maxFraction = 0;
            for (const auto& track : definitions)
                if (track.mKind == TrackKind::Fraction)
                    maxFraction = std::max(maxFraction, track.mValue);

            double fractions = 0;
            double unit = 0;
            for (std::size_t i = 0; i < preferred.size(); ++i)
            {
                const auto track = i < definitions.size() ? definitions[i] : GridTrack{};
                if (track.mKind != TrackKind::Fraction)
                    fixed += track.mKind == TrackKind::Auto ? preferred[i] : track.mValue;
                else if (maxFraction > 0)
                {
                    const double share = track.mValue / maxFraction;
                    fractions += share;
                    if (preferred[i] > 0 && track.mValue > 0)
                        unit = std::max(unit, preferred[i] / share);
                }
            }
            return intrinsicPixels(fixed + fractions * unit);
        }
    }

    std::vector<LayoutRect> arrange(
        const ContainerLayout& layout, const LayoutSize& size, std::span<const LayoutItem> children)
    {
        if (children.empty())
            return {};
        if (const auto* value = std::get_if<FlexLayout>(&layout))
            return flex(*value, size, children);
        return grid(std::get<GridLayout>(layout), size, children);
    }

    LayoutSize measureLayout(const ContainerLayout& layout, const LayoutSize& available, bool fitWidth, bool fitHeight,
        std::span<const LayoutItem> children)
    {
        if (const auto* value = std::get_if<GridLayout>(&layout))
        {
            const auto grid = measureGrid(*value, children);
            return { intrinsicTracks(value->mColumns, grid.mWidths, value->mColumnGap),
                intrinsicTracks(value->mRows, grid.mHeights, value->mRowGap) };
        }
        if (children.empty())
            return {};
        const auto& flex = std::get<FlexLayout>(layout);
        const bool row = flex.mDirection == FlexDirection::Row;
        const bool fitMain = row ? fitWidth : fitHeight;
        double main = static_cast<double>(children.size() - 1) * flex.mGap;
        for (const auto& child : children)
            main += row ? child.mPreferred.mWidth : child.mPreferred.mHeight;
        const double lineSpace = !flex.mWrap || fitMain ? main : (row ? available.mWidth : available.mHeight);
        const double cross = flexCrossSize(flexLines(children, row, lineSpace, flex.mGap), flex.mGap);
        return row ? LayoutSize(intrinsicPixels(main), intrinsicPixels(cross))
                   : LayoutSize(intrinsicPixels(cross), intrinsicPixels(main));
    }
}
