#include "inputevent.hpp"

#include <components/sdlutil/events.hpp>

#include "binding.hpp"
#include "sharedvalues.hpp"

namespace LuaUtil
{
    namespace
    {
        constexpr char keyEventType[] = "OpenMW.Input.KeyEvent";
        constexpr char touchEventType[] = "OpenMW.Input.TouchpadEvent";
    }

    void pushKeyEvent(lua_State* lua, const SDL_Keysym& event)
    {
        using namespace LuaUtil::Binding;
        if (luaL_newmetatable(lua, keyEventType))
        {
            setFunction<+[](lua_State* state) -> int {
                const auto& key = *static_cast<const SDL_Keysym*>(luaL_checkudata(state, 1, keyEventType));
                const auto name = checkString(state, 2);
                if (name == "symbol")
                {
                    const char symbol = static_cast<char>(key.sym);
                    lua_pushlstring(state, &symbol, key.sym > 0 && key.sym <= 255 ? 1 : 0);
                }
                else if (name == "code")
                    lua_pushinteger(state, key.scancode);
                else if (name == "withShift")
                    lua_pushboolean(state, (key.mod & KMOD_SHIFT) != 0);
                else if (name == "withCtrl")
                    lua_pushboolean(state, (key.mod & KMOD_CTRL) != 0);
                else if (name == "withAlt")
                    lua_pushboolean(state, (key.mod & KMOD_ALT) != 0);
                else if (name == "withSuper")
                    lua_pushboolean(state, (key.mod & KMOD_GUI) != 0);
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
