#ifndef NUMIDIUM_MWLUAV2_CLASSES_LAYOUTBINDINGS_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_LAYOUTBINDINGS_HPP

#include <string_view>

#include "../layoutengine/layout.hpp"

struct lua_State;

namespace LuaV2
{
    bool pushLayoutProperty(
        lua_State* lua, std::string_view key, const ContainerLayout& layout, const LayoutItem& item);
    bool assignLayoutProperty(lua_State* lua, std::string_view key, ContainerLayout& layout, LayoutItem& item);
}

#endif
