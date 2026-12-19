#include "displayservice.hpp"

#include <algorithm>
#include <functional>

#include <components/sdlutil/display.hpp>

#include <components/lua/binding.hpp>
#include <components/settings/values.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int listDisplayModes(lua_State* state);
    }

    void registerDisplayService(lua_State* lua)
    {
        lua_newtable(lua);
        setFunction<listDisplayModes>(lua, "GetDisplayModes");
#ifdef _WIN32
        lua_pushboolean(lua, true);
#else
        lua_pushboolean(lua, false);
#endif
        lua_setfield(lua, -2, "SupportsGammaCorrection");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "DisplayService");
    }

    std::vector<Resolution> getDisplayModes()
    {
        const int display = Settings::video().mScreen;
        int count = 0;
        auto modes = SDLUtil::displayModes(display, count);
        std::vector<Resolution> result;
        for (int i = 0; modes && i < count; ++i)
        {
            const auto& mode = *modes[i];
            if (mode.w > 0 && mode.h > 0)
                result.push_back({ mode.w, mode.h });
        }
        std::ranges::sort(result, std::greater{});
        result.erase(std::unique(result.begin(), result.end()), result.end());
        return result;
    }

    void pushResolution(lua_State* lua, Resolution resolution)
    {
        lua_createtable(lua, 0, 2);
        lua_pushinteger(lua, resolution.mWidth);
        lua_setfield(lua, -2, "Width");
        lua_pushinteger(lua, resolution.mHeight);
        lua_setfield(lua, -2, "Height");
        lua_setreadonly(lua, -1, true);
    }

    namespace
    {
        int listDisplayModes(lua_State* state)
        {
            const auto modes = getDisplayModes();
            lua_createtable(state, static_cast<int>(modes.size()), 0);
            int index = 0;
            for (const Resolution mode : modes)
            {
                pushResolution(state, mode);
                lua_rawseti(state, -2, ++index);
            }
            lua_setreadonly(state, -1, true);
            return 1;
        }
    }
}
