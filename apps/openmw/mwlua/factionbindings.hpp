#ifndef MWLUA_FACTIONBINDINGS_H
#define MWLUA_FACTIONBINDINGS_H

struct lua_State;

namespace ESM
{
    struct Faction;
}

namespace MWLua
{
    struct Context;

    void pushCoreFactionBindings(lua_State* lua);
    void addMutableFactionType(lua_State* lua);
    ESM::Faction tableToFaction(lua_State* lua, int index);
}

#endif // MWLUA_FACTIONBINDINGS_H
