#ifndef MWLUA_OBJECTBINDINGS_H
#define MWLUA_OBJECTBINDINGS_H

struct lua_State;

namespace MWLua
{
    struct Context;

    void initObjectBindingsForLocalScripts(const Context& context);
    void initObjectBindingsForGlobalScripts(const Context& context);
    int indexLocalObject(lua_State* lua);
}

#endif // MWLUA_OBJECTBINDINGS_H
