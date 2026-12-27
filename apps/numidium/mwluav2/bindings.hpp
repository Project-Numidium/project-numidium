#ifndef NUMIDIUM_MWLUAV2_BINDINGS_HPP
#define NUMIDIUM_MWLUAV2_BINDINGS_HPP

#include "classes/ui.hpp"

namespace LuaV2
{
    class Client;
    class Runtime;
    struct Source;

    class Bindings
    {
    public:
        static void registerTypes(lua_State* lua);
        static void contentLoaded(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
        static void engineReady(lua_State* lua, Client& client, const std::shared_ptr<UiRuntime::Screen>& screen, bool worldReady);
        static void startClient(const Source& entry, Runtime& scope, Client& client, bool application = true);

    private:
        static void pushClient(lua_State* lua, int require, Runtime& scope, Client& client,
            const std::shared_ptr<UiRuntime::Screen>& screen);
    };
}

#endif
