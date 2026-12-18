#ifndef COMPONENTS_LUA_INPUTEVENT_H
#define COMPONENTS_LUA_INPUTEVENT_H

struct lua_State;
struct SDL_KeyboardEvent;

namespace SDLUtil
{
    struct TouchEvent;
}

namespace LuaUtil
{
    void pushKeyEvent(lua_State* lua, const SDL_KeyboardEvent& event);
    void pushTouchEvent(lua_State* lua, const SDLUtil::TouchEvent& event);
}

#endif
