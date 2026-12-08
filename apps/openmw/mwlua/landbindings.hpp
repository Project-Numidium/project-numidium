#ifndef MWLUA_LANDBINDINGS_H
#define MWLUA_LANDBINDINGS_H

struct lua_State;

namespace MWLua
{
    void pushCoreLandBindings(lua_State* lua);
}

#endif
