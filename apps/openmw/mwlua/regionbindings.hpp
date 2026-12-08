#ifndef MWLUA_REGIONBINDINGS_H
#define MWLUA_REGIONBINDINGS_H

struct lua_State;

namespace MWLua
{
    struct Context;
    void pushCoreRegionBindings(lua_State* lua);
}

#endif // MWLUA_REGIONBINDINGS_H
