#ifndef NUMIDIUM_COMPONENTS_LUAV2_SIGNAL_H
#define NUMIDIUM_COMPONENTS_LUAV2_SIGNAL_H

#include <components/lua/binding.hpp>

#include <functional>
#include <memory>
#include <variant>
#include <vector>

namespace LuaV2
{
    // One runtime owns the signal and its callbacks until VM shutdown.
    class RuntimeSignal
    {
    public:
        using PushArgument = std::function<void(lua_State*)>;
        using Argument = std::variant<std::monostate, double, std::string_view, PushArgument>;

        void push(lua_State* lua);
        void invalidate()
        {
            mListeners.clear();
            mActive = false;
        }
        void emit(Argument argument = {});
        void emitArguments(const std::function<int(lua_State*)>& push);
        bool approve(std::string_view source);
        bool approve(const PushArgument& push, const std::function<bool(lua_State*)>& readResponse);

    private:
        static int connect(lua_State* lua);
        static int disconnect(lua_State* lua);

        using Callback = LuaUtil::Binding::RegistryRef;
        using Connection = std::weak_ptr<Callback>;
        bool mActive = true;
        std::vector<std::shared_ptr<Callback>> mListeners;
    };
}

#endif
