#ifndef OPENMW_MWLUA_DEBUGBINDINGS_H
#define OPENMW_MWLUA_DEBUGBINDINGS_H

struct lua_State;

namespace MWLua
{
    class LuaManager;

    void pushDebugPackage(lua_State* lua, LuaManager& manager);
}

#endif // OPENMW_MWLUA_DEBUGBINDINGS_H
