#ifndef OPENMW_MWLUAV2_BINDINGS_HPP
#define OPENMW_MWLUAV2_BINDINGS_HPP

#include "objects/ui.hpp"

namespace LuaUtil
{
    class ScriptsContainer;
}

namespace LuaV2
{
    class Bindings
    {
    public:
        static void registerGlobal(UiRuntime& runtime, LuaUtil::ScriptsContainer& scripts, lua_State* lua, bool menu);

    private:
        template <bool Menu>
        static int initialize(lua_State* lua);
    };
}

#endif
