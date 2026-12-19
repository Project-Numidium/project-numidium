#ifndef MWLUA_RACEBINDINGS_H
#define MWLUA_RACEBINDINGS_H

struct lua_State;

namespace ESM
{
    struct Race;
}

namespace MWLua
{
    struct Context;

    void pushRaceRecordBindings(lua_State* lua);
    void addMutableRaceType(lua_State* lua);
    ESM::Race tableToRace(lua_State* lua, int index);
}

#endif // MWLUA_RACEBINDINGS_H
