#include "signal.hpp"

#include "call.hpp"

#include <components/debug/debuglog.hpp>

#include <algorithm>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr char connectionType[] = "LuaV2.RuntimeConnection";
    }

    void RuntimeSignal::push(lua_State* lua)
    {
        if (luaL_newmetatable(lua, connectionType))
        {
            lua_newtable(lua);
            setFunction<disconnect>(lua, "Disconnect");
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "__index");
            lua_pushboolean(lua, false);
            lua_setfield(lua, -2, "__metatable");
            lua_setreadonly(lua, -1, true);
        }
        lua_pop(lua, 1);

        lua_newtable(lua);
        lua_pushlightuserdata(lua, this);
        setFunction<connect>(lua, "Connect", 1);
        lua_setreadonly(lua, -1, true);
    }

    int RuntimeSignal::connect(lua_State* lua)
    {
        auto& signal = *static_cast<RuntimeSignal*>(lua_touserdata(lua, lua_upvalueindex(1)));
        luaL_checktype(lua, 2, LUA_TFUNCTION);
        if (!lua_isnoneornil(lua, 3))
            throw std::invalid_argument("Runtime connections cannot have widget owners");

        if (!signal.mActive)
            throw std::runtime_error("Object is no longer available");
        auto& listeners = signal.mListeners;
        std::erase_if(listeners, [](const auto& listener) { return !*listener; });
        if (listeners.size() >= 256)
            throw std::runtime_error("Runtime event listener limit reached");

        auto listener = std::make_shared<Callback>(lua, 2);
        pushUserdata(lua, connectionType, Connection(listener));
        listeners.push_back(std::move(listener));
        return 1;
    }

    int RuntimeSignal::disconnect(lua_State* lua)
    {
        auto* connection = static_cast<Connection*>(luaL_checkudata(lua, 1, connectionType));
        if (auto listener = connection->lock())
            *listener = {};
        return 0;
    }

    bool RuntimeSignal::approve(std::string_view source)
    {
        return approve([&](lua_State* lua) { pushString(lua, source); },
            [](lua_State* lua) { return checkBoolean(lua, -1); });
    }

    bool RuntimeSignal::approve(const PushArgument& push, const std::function<bool(lua_State*)>& readResponse)
    {
        bool allowed = mActive;
        const auto listeners = mListeners;
        for (const auto& listener : listeners)
        {
            if (!*listener)
                continue;
            try
            {
                runProtected(listener->state(), [&](lua_State* lua) {
                    listener->push(lua);
                    push(lua);
                    call(lua, 1, 1);
                    const bool result = readResponse(lua);
                    allowed = allowed && result;
                });
            }
            catch (const std::exception& error)
            {
                allowed = false;
                Log(Debug::Error) << "Luau request denied: " << error.what();
            }
        }
        return allowed;
    }

    void RuntimeSignal::emit(Argument argument)
    {
        emitArguments([&](lua_State* state) {
            if (const auto* seconds = std::get_if<double>(&argument))
                lua_pushnumber(state, *seconds);
            else if (const auto* text = std::get_if<std::string_view>(&argument))
                pushString(state, *text);
            else if (const auto* push = std::get_if<PushArgument>(&argument))
                (*push)(state);
            return std::holds_alternative<std::monostate>(argument) ? 0 : 1;
        });
    }

    void RuntimeSignal::emitArguments(const std::function<int(lua_State*)>& push)
    {
        // A callback can add listeners or disconnect itself and later listeners during dispatch.
        const auto listeners = mListeners;
        for (const auto& listener : listeners)
        {
            if (!*listener)
                continue;
            try
            {
                runProtected(listener->state(), [&](lua_State* state) {
                    listener->push(state);
                    call(state, push(state), 0);
                });
            }
            catch (const std::exception& e)
            {
                *listener = {};
                Log(Debug::Error) << "Luau callback disconnected: " << e.what();
            }
        }
    }
}
