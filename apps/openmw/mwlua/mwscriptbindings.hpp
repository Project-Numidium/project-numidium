#ifndef MWLUA_MWSCRIPTBINDINGS_H
#define MWLUA_MWSCRIPTBINDINGS_H

struct lua_State;

namespace MWLua
{
    struct Context;

    void pushMWScriptBindings(const Context& context);
}

#endif // MWLUA_MWSCRIPTBINDINGS_H
