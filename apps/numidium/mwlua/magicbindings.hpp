#ifndef MWLUA_MAGICBINDINGS_H
#define MWLUA_MAGICBINDINGS_H

struct lua_State;

namespace MWLua
{
    struct Context;

    void pushCoreMagicBindings(lua_State* lua);
    void addActorMagicBindings(lua_State* lua, const Context& context);
}

#endif // MWLUA_MAGICBINDINGS_H
