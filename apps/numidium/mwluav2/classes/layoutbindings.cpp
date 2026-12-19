#include "layoutbindings.hpp"

#include "../datatypes/layoutvalues.hpp"
#include "../enums/enums.hpp"

#include <cmath>

#include <components/lua/binding.hpp>

namespace LuaV2
{
    namespace
    {
        using namespace LuaUtil::Binding;
        constexpr int maxTracks = 1024;

        void pushLimit(lua_State* lua, std::optional<int> value)
        {
            if (value)
                lua_pushinteger(lua, *value);
            else
                lua_pushnil(lua);
        }

        SizeLimits readLimits(lua_State* lua, SizeLimits limits, bool minimum)
        {
            auto& value = minimum ? limits.mMin : limits.mMax;
            if (lua_isnil(lua, 3))
                value.reset();
            else
                value = checkInteger<unsigned short>(lua, 3);
            if (limits.mMin && limits.mMax && *limits.mMin > *limits.mMax)
                throw std::runtime_error("Minimum size cannot exceed maximum size");
            return limits;
        }

        void pushOptionalAlignment(lua_State* lua, std::optional<Alignment> value)
        {
            if (value)
                pushAlignment(lua, *value);
            else
                lua_pushnil(lua);
        }

        std::optional<Alignment> readSelfAlignment(lua_State* lua)
        {
            if (lua_isnil(lua, 3))
                return std::nullopt;
            return readAlignment(lua, 3);
        }

        std::optional<int> readGridIndex(lua_State* lua)
        {
            if (lua_isnil(lua, 3))
                return std::nullopt;
            const int index = checkInteger(lua, 3);
            if (index < 1 || index > maxTracks)
                throw std::runtime_error(std::format("Grid index must be between 1 and {}", maxTracks));
            return index;
        }

        void pushGridIndex(lua_State* lua, std::optional<int> index)
        {
            if (index)
                lua_pushinteger(lua, *index);
            else
                lua_pushnil(lua);
        }

        std::vector<GridTrack> readTracks(lua_State* lua)
        {
            if (lua_type(lua, 3) != LUA_TTABLE)
                throw std::runtime_error("Expected an array of UI.GridTrack values");
            const int count = lua_objlen(lua, 3);
            if (count > maxTracks)
                throw std::runtime_error(std::format("Grid template may contain at most {} tracks", maxTracks));
            lua_pushnil(lua);
            while (lua_next(lua, 3))
            {
                const int index = checkInteger(lua, -2);
                if (index < 1 || index > count)
                    throw std::runtime_error("Grid template must be a dense array");
                lua_pop(lua, 1);
            }
            std::vector<GridTrack> tracks;
            tracks.reserve(count);
            for (int i = 1; i <= count; ++i)
            {
                lua_rawgeti(lua, 3, i);
                const auto* track = static_cast<const GridTrack*>(testUserdata(lua, -1, gridTrackType));
                if (!track)
                    throw std::runtime_error(std::format("Expected UI.GridTrack at index {}", i));
                tracks.push_back(*track);
                lua_pop(lua, 1);
            }
            return tracks;
        }

        void pushTracks(lua_State* lua, const std::vector<GridTrack>& tracks)
        {
            lua_createtable(lua, static_cast<int>(tracks.size()), 0);
            int i = 1;
            for (const auto& track : tracks)
            {
                pushUserdata(lua, gridTrackType, track);
                lua_rawseti(lua, -2, i++);
            }
        }

    }

    bool pushLayoutProperty(lua_State* lua, std::string_view key, const ContainerLayout& layout, const LayoutItem& item)
    {
        if (key == "MinWidth")
            pushLimit(lua, item.mWidth.mMin);
        else if (key == "MaxWidth")
            pushLimit(lua, item.mWidth.mMax);
        else if (key == "MinHeight")
            pushLimit(lua, item.mHeight.mMin);
        else if (key == "MaxHeight")
            pushLimit(lua, item.mHeight.mMax);
        else if (key == "AspectRatio")
        {
            if (item.mAspect.mRatio)
                lua_pushnumber(lua, *item.mAspect.mRatio);
            else
                lua_pushnil(lua);
        }
        else if (key == "DominantAxis")
            pushDominantAxis(lua, item.mAspect.mAxis);
        else if (key == "FlexGrow")
            lua_pushnumber(lua, item.mFlexGrow);
        else if (key == "FlexShrink")
            lua_pushnumber(lua, item.mFlexShrink);
        else if (key == "FlexAlignSelf")
            pushOptionalAlignment(lua, item.mFlexAlignSelf);
        else if (key == "GridAlignSelf")
            pushOptionalAlignment(lua, item.mGridAlignSelf);
        else if (key == "GridJustifySelf")
            pushOptionalAlignment(lua, item.mGridJustifySelf);
        else if (key == "GridColumn")
            pushGridIndex(lua, item.mGridColumn);
        else if (key == "GridRow")
            pushGridIndex(lua, item.mGridRow);
        else if (const auto* flex = std::get_if<FlexLayout>(&layout))
        {
            if (key == "FlexDirection")
                pushFlexDirection(lua, flex->mDirection);
            else if (key == "FlexAlignItems")
                pushAlignment(lua, flex->mAlignItems);
            else if (key == "FlexAlignContent")
                pushAlignment(lua, flex->mAlignContent);
            else if (key == "FlexJustifyContent")
                pushJustification(lua, flex->mJustifyContent);
            else if (key == "FlexGap")
                lua_pushinteger(lua, flex->mGap);
            else if (key == "FlexWrap")
                lua_pushboolean(lua, flex->mWrap);
            else
                return false;
        }
        else if (const auto* grid = std::get_if<GridLayout>(&layout))
        {
            if (key == "GridTemplateRows")
                pushTracks(lua, grid->mRows);
            else if (key == "GridTemplateColumns")
                pushTracks(lua, grid->mColumns);
            else if (key == "GridAlignItems")
                pushAlignment(lua, grid->mAlignItems);
            else if (key == "GridJustifyItems")
                pushAlignment(lua, grid->mJustifyItems);
            else if (key == "GridColumnGap")
                lua_pushinteger(lua, grid->mColumnGap);
            else if (key == "GridRowGap")
                lua_pushinteger(lua, grid->mRowGap);
            else
                return false;
        }
        else
            return false;
        return true;
    }

    bool assignLayoutProperty(lua_State* lua, std::string_view key, ContainerLayout& layout, LayoutItem& item)
    {
        if (key == "MinWidth" || key == "MaxWidth")
            item.mWidth = readLimits(lua, item.mWidth, key == "MinWidth");
        else if (key == "MinHeight" || key == "MaxHeight")
            item.mHeight = readLimits(lua, item.mHeight, key == "MinHeight");
        else if (key == "AspectRatio")
        {
            if (lua_isnil(lua, 3))
                item.mAspect.mRatio.reset();
            else
            {
                const auto ratio = checkNumber(lua, 3);
                if (!std::isfinite(ratio) || ratio <= 0)
                    throw std::runtime_error("AspectRatio must be positive and finite");
                item.mAspect.mRatio = ratio;
            }
        }
        else if (key == "DominantAxis")
            item.mAspect.mAxis = readDominantAxis(lua, 3);
        else if (key == "FlexGrow")
            item.mFlexGrow = readNonnegativeLayoutValue(lua, 3);
        else if (key == "FlexShrink")
            item.mFlexShrink = readNonnegativeLayoutValue(lua, 3);
        else if (key == "FlexAlignSelf")
            item.mFlexAlignSelf = readSelfAlignment(lua);
        else if (key == "GridAlignSelf")
            item.mGridAlignSelf = readSelfAlignment(lua);
        else if (key == "GridJustifySelf")
            item.mGridJustifySelf = readSelfAlignment(lua);
        else if (key == "GridColumn")
            item.mGridColumn = readGridIndex(lua);
        else if (key == "GridRow")
            item.mGridRow = readGridIndex(lua);
        else if (auto* flex = std::get_if<FlexLayout>(&layout))
        {
            if (key == "FlexDirection")
                flex->mDirection = readFlexDirection(lua, 3);
            else if (key == "FlexAlignItems")
                flex->mAlignItems = readAlignment(lua, 3);
            else if (key == "FlexAlignContent")
                flex->mAlignContent = readAlignment(lua, 3);
            else if (key == "FlexJustifyContent")
                flex->mJustifyContent = readJustification(lua, 3);
            else if (key == "FlexGap")
                flex->mGap = checkInteger<unsigned short>(lua, 3);
            else if (key == "FlexWrap")
                flex->mWrap = checkBoolean(lua, 3);
            else
                return false;
        }
        else if (auto* grid = std::get_if<GridLayout>(&layout))
        {
            if (key == "GridTemplateRows")
                grid->mRows = readTracks(lua);
            else if (key == "GridTemplateColumns")
                grid->mColumns = readTracks(lua);
            else if (key == "GridAlignItems")
                grid->mAlignItems = readAlignment(lua, 3);
            else if (key == "GridJustifyItems")
                grid->mJustifyItems = readAlignment(lua, 3);
            else if (key == "GridColumnGap")
                grid->mColumnGap = checkInteger<unsigned short>(lua, 3);
            else if (key == "GridRowGap")
                grid->mRowGap = checkInteger<unsigned short>(lua, 3);
            else
                return false;
        }
        else
            return false;
        return true;
    }
}
