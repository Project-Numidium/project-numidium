#ifndef COMPONENTS_LUA_L10N_H
#define COMPONENTS_LUA_L10N_H

struct lua_State;

namespace L10n
{
    class Manager;
}

namespace LuaUtil
{
    void pushL10nLoader(lua_State* lua, L10n::Manager* manager);
}

#endif // COMPONENTS_LUA_L10N_H
