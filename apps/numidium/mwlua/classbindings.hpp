#ifndef MWLUA_CLASSBINDINGS_H
#define MWLUA_CLASSBINDINGS_H

struct lua_State;

namespace ESM
{
    struct Class;
}

namespace MWLua
{
    struct Context;

    void pushClassRecordBindings(lua_State* lua);
    void addMutableClassType(lua_State* lua);
    ESM::Class tableToClass(lua_State* lua, int index);
}

#endif // MWLUA_CLASSBINDINGS_H
