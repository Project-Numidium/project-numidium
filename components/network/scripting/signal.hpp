#ifndef OPENMW_NETWORK_SCRIPTING_SIGNAL_H
#define OPENMW_NETWORK_SCRIPTING_SIGNAL_H

#include <components/lua/binding.hpp>

#include <variant>
#include <vector>

namespace Network::Scripting
{
    // The headless and client VMs have no UI screen or widget lifetime.
    class Signal
    {
    public:
        using Argument = std::variant<std::monostate, double, std::string_view>;

        void push(lua_State* lua);
        void emit(lua_State* lua, Argument argument = {});

    private:
        static int connect(lua_State* lua);
        static int disconnect(lua_State* lua);

        using Callback = LuaUtil::Binding::RegistryRef;
        using Connection = std::weak_ptr<Callback>;
        std::vector<std::shared_ptr<Callback>> mListeners;
    };
}

#endif
