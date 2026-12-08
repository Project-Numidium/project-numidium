#ifndef MWLUA_BIRTHSIGNBINDINGS_H
#define MWLUA_BIRTHSIGNBINDINGS_H

struct lua_State;

struct lua_State;

namespace ESM
{
    struct BirthSign;
}

namespace MWLua
{
    struct Context;

    void pushBirthSignRecordBindings(lua_State* lua);
    const ESM::BirthSign* readBirthSign(lua_State* lua, int index);
}

#endif // MWLUA_BIRTHSIGNBINDINGS_H
