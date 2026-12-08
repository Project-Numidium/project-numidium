#ifndef MWLUA_COREMWSCRIPTBINDINGS_H
#define MWLUA_COREMWSCRIPTBINDINGS_H

struct lua_State;

namespace MWLua
{
    struct Context;

    void pushCoreMwScriptBindings(lua_State* lua);
}

#endif // MWLUA_COREMWSCRIPTBINDINGS_H
