#ifndef MWLUA_WORLDBINDINGS_H
#define MWLUA_WORLDBINDINGS_H

struct lua_State;

namespace MWLua
{
    struct Context;

    void pushWorldPackage(const Context& context);
}

#endif // MWLUA_WORLDBINDINGS_H
