#ifndef MWLUA_ITEMDATA_H
#define MWLUA_ITEMDATA_H

struct lua_State;

namespace MWLua
{
    struct Context;

    void addItemDataBindings(lua_State* lua, const Context& context);

}
#endif // MWLUA_ITEMDATA_H
