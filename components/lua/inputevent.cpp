#include "inputevent.hpp"

#include <components/sdlutil/events.hpp>

#include "binding.hpp"
#include "sharedvalues.hpp"

namespace LuaUtil
{
    namespace
    {
        constexpr char keyEventType[] = "Numidium.Input.KeyEvent";
        constexpr char touchEventType[] = "Numidium.Input.TouchpadEvent";
    }

    void pushKeyEvent(lua_State* lua, const SDL_KeyboardEvent& event)
    {
        using namespace LuaUtil::Binding;
        if (luaL_newmetatable(lua, keyEventType))
        {
            setFunction<+[](lua_State* state) -> int {
                const auto& key = *static_cast<const SDL_KeyboardEvent*>(luaL_checkudata(state, 1, keyEventType));
                const auto name = checkString(state, 2);
                if (name == "symbol")
                {
                    const char symbol = static_cast<char>(key.key);
                    lua_pushlstring(state, &symbol, key.key > 0 && key.key <= 255 ? 1 : 0);
                }
                else if (name == "code")
                    lua_pushinteger(state, key.scancode);
                else if (name == "withShift")
                    lua_pushboolean(state, (key.mod & SDL_KMOD_SHIFT) != 0);
                else if (name == "withCtrl")
                    lua_pushboolean(state, (key.mod & SDL_KMOD_CTRL) != 0);
                else if (name == "withAlt")
                    lua_pushboolean(state, (key.mod & SDL_KMOD_ALT) != 0);
                else if (name == "withSuper")
                    lua_pushboolean(state, (key.mod & SDL_KMOD_GUI) != 0);
                else
                    lua_pushnil(state);
                return 1;
            }>(lua, "__index");
        }
        lua_pop(lua, 1);
        pushUserdata(lua, keyEventType, event);
    }

    void pushTouchEvent(lua_State* lua, const SDLUtil::TouchEvent& event)
    {
        using namespace LuaUtil::Binding;
        if (luaL_newmetatable(lua, touchEventType))
        {
            setFunction<+[](lua_State* state) -> int {
                const auto& touch = *static_cast<const SDLUtil::TouchEvent*>(luaL_checkudata(state, 1, touchEventType));
                const auto name = checkString(state, 2);
                if (name == "device")
                    lua_pushinteger(state, touch.mDevice);
                else if (name == "finger")
                    lua_pushinteger(state, touch.mFinger);
                else if (name == "position")
                    LuaUtil::pushMathValue(state, glm::vec2(touch.mX, touch.mY));
                else if (name == "pressure")
                    lua_pushnumber(state, touch.mPressure);
                else
                    lua_pushnil(state);
                return 1;
            }>(lua, "__index");
        }
        lua_pop(lua, 1);
        pushUserdata(lua, touchEventType, event);
    }
}
