#ifndef COMPONENTS_LUA_YAMLLOADER_H
#define COMPONENTS_LUA_YAMLLOADER_H

#include <iosfwd>
#include <string>

struct lua_State;

namespace LuaUtil
{
    // Push one Lua value, including nil for an empty document.
    void pushYaml(lua_State* lua, const std::string& input);

    void pushYaml(lua_State* lua, std::istream& input);
}

#endif // COMPONENTS_LUA_YAMLLOADER_H
