#ifndef OPENMW_LUAUI_REGISTERSCRIPTSETTINGS
#define OPENMW_LUAUI_REGISTERSCRIPTSETTINGS

struct lua_State;

namespace LuaUi
{
    // implemented in scriptsettings.cpp
    int registerSettingsPage(lua_State* lua);
    void clearSettings();
    int removeSettingsPage(lua_State* lua);
}

#endif // !OPENMW_LUAUI_REGISTERSCRIPTSETTINGS
