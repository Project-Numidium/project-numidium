#ifndef MWLUA_NEARBYBINDINGS_H
#define MWLUA_NEARBYBINDINGS_H

struct lua_State;

namespace MWPhysics
{
    class RayCastingResult;
}

namespace MWLua
{
    struct Context;

    void pushNearbyPackage(const Context& context);
    void pushRayResult(lua_State* lua, const MWPhysics::RayCastingResult& value);
}

#endif
