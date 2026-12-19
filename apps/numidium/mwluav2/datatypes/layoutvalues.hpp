#ifndef NUMIDIUM_MWLUAV2_DATATYPES_LAYOUTVALUES_HPP
#define NUMIDIUM_MWLUAV2_DATATYPES_LAYOUTVALUES_HPP

#include "../layoutengine/geometry.hpp"

#include <MyGUI_Types.h>

struct lua_State;

namespace LuaV2
{
    void registerLayoutValueTypes(lua_State* lua);
    void registerLayoutValues(lua_State* lua);

    void pushPixelVector(lua_State* lua, const MyGUI::IntPoint& value);
    double readNonnegativeLayoutValue(lua_State* lua, int index);

    inline constexpr char gridTrackType[] = "LuaV2.UI.GridTrack";
    inline constexpr char layoutVectorType[] = "LuaV2.UI.LayoutVector";
    inline constexpr char insetsType[] = "LuaV2.UI.Insets";
}

#endif
