#include "layoutvalues.hpp"

#include "../bindingcontext.hpp"
#include "../enums/enums.hpp"
#include "../layoutengine/layout.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr char pixelVectorType[] = "LuaV2.UI.PixelVector";

        int indexPixelVector(lua_State* state);
        int equalPixelVectors(lua_State* state);
        int indexGridTrack(lua_State* state);
        int autoTrack(lua_State* state);
        int pixelTrack(lua_State* state);
        int fractionTrack(lua_State* state);
        int createLayoutVector(lua_State* lua);
        int indexLayoutVector(lua_State* lua);
        int equalLayoutVectors(lua_State* lua);
        int createInsets(lua_State* lua);
        int indexInsets(lua_State* lua);
        int equalInsets(lua_State* lua);
    }

    void registerLayoutValueTypes(lua_State* lua)
    {
        beginMetatable(lua, pixelVectorType);
        setFunction<indexPixelVector>(lua, "__index");
        setFunction<equalPixelVectors>(lua, "__eq");
        lua_pop(lua, 1);

        beginMetatable(lua, gridTrackType);
        setFunction<indexGridTrack>(lua, "__index");
        lua_pop(lua, 1);

        beginMetatable(lua, layoutVectorType);
        setFunction<indexLayoutVector>(lua, "__index");
        setFunction<equalLayoutVectors>(lua, "__eq");
        lua_pop(lua, 1);

        beginMetatable(lua, insetsType);
        setFunction<indexInsets>(lua, "__index");
        setFunction<equalInsets>(lua, "__eq");
        lua_pop(lua, 1);
    }

    void registerLayoutValues(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<autoTrack>(lua, "Auto");
        setFunction<pixelTrack>(lua, "Pixels");
        setFunction<fractionTrack>(lua, "Fraction");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "GridTrack");

        lua_newtable(lua);
        setFunction<createLayoutVector>(lua, "new");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "LayoutVector");

        lua_newtable(lua);
        setFunction<createInsets>(lua, "new");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "Insets");
    }

    void pushPixelVector(lua_State* lua, const MyGUI::IntPoint& value)
    {
        pushUserdata(lua, pixelVectorType, value);
    }

    double readNonnegativeLayoutValue(lua_State* lua, int index)
    {
        const double value = checkNumber(lua, index);
        if (!std::isfinite(value) || value < 0)
            throw std::runtime_error("Expected a finite nonnegative number");
        return value;
    }

    namespace
    {
        int indexPixelVector(lua_State* state)
        {
            const auto* value = static_cast<const MyGUI::IntPoint*>(testUserdata(state, 1, pixelVectorType));
            if (!value)
                throw std::runtime_error("Expected a PixelVector");
            const auto key = checkString(state, 2);
            if (key == "X")
                lua_pushinteger(state, value->left);
            else if (key == "Y")
                lua_pushinteger(state, value->top);
            else
                throw std::runtime_error(std::format("Unknown PixelVector property '{}'", key));
            return 1;
        }

        int equalPixelVectors(lua_State* state)
        {
            const auto* left = static_cast<const MyGUI::IntPoint*>(testUserdata(state, 1, pixelVectorType));
            const auto* right = static_cast<const MyGUI::IntPoint*>(testUserdata(state, 2, pixelVectorType));
            lua_pushboolean(state, left && right && *left == *right);
            return 1;
        }

        int indexGridTrack(lua_State* state)
        {
            const auto* value = static_cast<const GridTrack*>(testUserdata(state, 1, gridTrackType));
            if (!value)
                throw std::runtime_error("Expected UI.GridTrack");
            const auto key = checkString(state, 2);
            if (key == "Kind")
                pushGridTrackKind(state, value->mKind);
            else if (key == "Value")
                lua_pushnumber(state, value->mValue);
            else
                throw std::runtime_error(std::format("Unknown GridTrack property '{}'", key));
            return 1;
        }

        int autoTrack(lua_State* state)
        {
            pushUserdata(state, gridTrackType, GridTrack{});
            return 1;
        }

        int pixelTrack(lua_State* state)
        {
            pushUserdata(
                state, gridTrackType, GridTrack{ TrackKind::Pixels, double(checkInteger<unsigned short>(state, 1)) });
            return 1;
        }

        int fractionTrack(lua_State* state)
        {
            const double value = readNonnegativeLayoutValue(state, 1);
            if (value == 0)
                throw std::runtime_error("Grid fraction must be positive");
            pushUserdata(state, gridTrackType, GridTrack{ TrackKind::Fraction, value });
            return 1;
        }

        LayoutAxis readLayoutAxis(lua_State* lua, int scaleIndex)
        {
            const double scale = checkNumber(lua, scaleIndex);
            if (!std::isfinite(scale))
                throw std::runtime_error("Layout scale must be finite");
            return { scale, checkInteger<int>(lua, scaleIndex + 1) };
        }

        int indexLayoutVector(lua_State* lua)
        {
            const auto& value = handle<LayoutVector>(lua, 1, layoutVectorType);
            const auto key = checkString(lua, 2);
            if (key == "XScale")
                lua_pushnumber(lua, value.mX.mScale);
            else if (key == "XOffset")
                lua_pushinteger(lua, value.mX.mOffset);
            else if (key == "YScale")
                lua_pushnumber(lua, value.mY.mScale);
            else if (key == "YOffset")
                lua_pushinteger(lua, value.mY.mOffset);
            else
                throw std::runtime_error(std::format("Unknown LayoutVector property '{}'", key));
            return 1;
        }

        int indexInsets(lua_State* lua)
        {
            const auto& value = handle<Insets>(lua, 1, insetsType);
            const auto key = checkString(lua, 2);
            if (key == "Left")
                lua_pushinteger(lua, value.mLeft);
            else if (key == "Top")
                lua_pushinteger(lua, value.mTop);
            else if (key == "Right")
                lua_pushinteger(lua, value.mRight);
            else if (key == "Bottom")
                lua_pushinteger(lua, value.mBottom);
            else
                throw std::runtime_error(std::format("Unknown Insets property '{}'", key));
            return 1;
        }
        int createLayoutVector(lua_State* state)
        {
            pushUserdata(state, layoutVectorType, LayoutVector{ readLayoutAxis(state, 1), readLayoutAxis(state, 3) });
            return 1;
        }

        int createInsets(lua_State* state)
        {
            pushUserdata(state, insetsType,
                Insets{ checkInteger<unsigned short>(state, 1), checkInteger<unsigned short>(state, 2),
                    checkInteger<unsigned short>(state, 3), checkInteger<unsigned short>(state, 4) });
            return 1;
        }

        int equalLayoutVectors(lua_State* state)
        {
            const auto* left = static_cast<const LayoutVector*>(testUserdata(state, 1, layoutVectorType));
            const auto* right = static_cast<const LayoutVector*>(testUserdata(state, 2, layoutVectorType));
            lua_pushboolean(state, left && right && *left == *right);
            return 1;
        }

        int equalInsets(lua_State* state)
        {
            const auto* left = static_cast<const Insets*>(testUserdata(state, 1, insetsType));
            const auto* right = static_cast<const Insets*>(testUserdata(state, 2, insetsType));
            lua_pushboolean(state, left && right && *left == *right);
            return 1;
        }
    }
}
