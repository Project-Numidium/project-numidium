#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_CONTENTSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_CONTENTSERVICE_HPP

#include <string>
#include <string_view>

struct lua_State;

namespace LuaV2
{
    std::string cellDisplayName(std::string_view id);
    void registerContentService(lua_State* lua);
}

#endif
