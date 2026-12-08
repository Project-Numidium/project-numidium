#ifndef MWLUA_COREBINDINGS_H
#define MWLUA_COREBINDINGS_H

struct lua_State;

namespace MWLua
{
    struct Context;

    void addCoreTimeBindings(lua_State* lua, const Context& context);

    void pushCorePackage(const Context& context);
}

#endif // MWLUA_COREBINDINGS_H
