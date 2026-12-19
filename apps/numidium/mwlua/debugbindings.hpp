#ifndef NUMIDIUM_MWLUA_DEBUGBINDINGS_H
#define NUMIDIUM_MWLUA_DEBUGBINDINGS_H

struct lua_State;

namespace MWLua
{
    class LuaManager;

    void pushDebugPackage(lua_State* lua, LuaManager& manager);
}

#endif // NUMIDIUM_MWLUA_DEBUGBINDINGS_H
