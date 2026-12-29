#ifndef NUMIDIUM_MWLUAV2_PERFORMANCESERVICE_HPP
#define NUMIDIUM_MWLUAV2_PERFORMANCESERVICE_HPP

struct lua_State;

namespace Misc
{
    struct Performance;
}

namespace LuaV2
{
    void registerPerformanceService(lua_State* lua, Misc::Performance& performance);
}

#endif
