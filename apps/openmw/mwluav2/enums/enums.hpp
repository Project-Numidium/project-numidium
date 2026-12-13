#ifndef OPENMW_MWLUAV2_ENUMS_ENUMS_HPP
#define OPENMW_MWLUAV2_ENUMS_ENUMS_HPP

#include <components/sdlutil/vsyncmode.hpp>
#include <components/settings/windowmode.hpp>

#include "inputdevice.hpp"
#include "layoutenums.hpp"

struct lua_State;

namespace LuaV2
{
    void registerEnums(lua_State* lua);
    void pushEnums(lua_State* lua);

    void pushAlignment(lua_State* lua, Alignment value);
    Alignment readAlignment(lua_State* lua, int index);
    void pushJustification(lua_State* lua, Justification value);
    Justification readJustification(lua_State* lua, int index);
    void pushFlexDirection(lua_State* lua, FlexDirection value);
    FlexDirection readFlexDirection(lua_State* lua, int index);
    void pushDominantAxis(lua_State* lua, DominantAxis value);
    DominantAxis readDominantAxis(lua_State* lua, int index);
    void pushGridTrackKind(lua_State* lua, TrackKind value);
    void pushInputDevice(lua_State* lua, InputDevice value);
    void pushWindowMode(lua_State* lua, Settings::WindowMode value);
    Settings::WindowMode readWindowMode(lua_State* lua, int index);
    void pushVSyncMode(lua_State* lua, SDLUtil::VSyncMode value);
    SDLUtil::VSyncMode readVSyncMode(lua_State* lua, int index);
}

#endif
