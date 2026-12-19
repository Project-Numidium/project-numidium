#ifndef MWLUA_STATS_H
#define MWLUA_STATS_H

struct lua_State;

namespace ESM
{
    struct Attribute;
    struct Skill;
}

namespace MWLua
{
    struct Context;

    void addActorStatsBindings(lua_State* lua, const Context& context);
    void addNpcStatsBindings(lua_State* lua, const Context& context);
    void pushCoreStatsBindings(lua_State* lua);

    ESM::Attribute tableToAttribute(lua_State* lua, int index);
    void addMutableAttributeType(lua_State* lua);

    ESM::Skill tableToSkill(lua_State* lua, int index);
    void addMutableSkillType(lua_State* lua);
}

#endif
