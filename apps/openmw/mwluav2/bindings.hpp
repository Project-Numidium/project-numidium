#ifndef OPENMW_MWLUAV2_BINDINGS_HPP
#define OPENMW_MWLUAV2_BINDINGS_HPP

#include "classes/ui.hpp"

namespace LuaUtil
{
    class ScriptsContainer;
}

namespace LuaV2
{
    class NetworkService;

    class Bindings
    {
    public:
        static void registerGlobal(UiRuntime& runtime, LuaUtil::ScriptsContainer& scripts, lua_State* lua,
            bool menu, NetworkService& network);

    private:
        template <bool Menu>
        static int initialize(lua_State* lua);
    };
}

#endif
