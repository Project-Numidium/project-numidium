#ifndef MWLUA_DIALOGUEBINDINGS_H
#define MWLUA_DIALOGUEBINDINGS_H

struct lua_State;

namespace MWLua
{
    struct Context;

    void pushCoreDialogueBindings(lua_State* lua);
}

#endif // MWLUA_DIALOGUEBINDINGS_H
