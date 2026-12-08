#ifndef COMPONENTS_LUA_MATHBINDINGS_H
#define COMPONENTS_LUA_MATHBINDINGS_H

struct lua_State;

namespace LuaUtil
{
    void pushMathPackage(lua_State* lua);
}

#endif
