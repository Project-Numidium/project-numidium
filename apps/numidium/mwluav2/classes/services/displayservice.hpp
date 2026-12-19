#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_DISPLAYSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_DISPLAYSERVICE_HPP

#include <compare>
#include <vector>

struct lua_State;

namespace LuaV2
{
    struct Resolution
    {
        int mWidth;
        int mHeight;
        auto operator<=>(const Resolution&) const = default;
    };

    std::vector<Resolution> getDisplayModes();
    void pushResolution(lua_State* lua, Resolution resolution);
    void registerDisplayService(lua_State* lua);
}

#endif
