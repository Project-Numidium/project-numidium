#include "signal.hpp"

#include "call.hpp"

#include <components/debug/debuglog.hpp>

#include <algorithm>

namespace Network::Scripting
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr char connectionType[] = "Multiplayer.Connection";
    }

    void Signal::push(lua_State* lua)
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

    int Signal::connect(lua_State* lua)
    {
        auto& signal = *static_cast<Signal*>(lua_touserdata(lua, lua_upvalueindex(1)));
        luaL_checktype(lua, 2, LUA_TFUNCTION);
        if (!lua_isnoneornil(lua, 3))
            throw std::invalid_argument("Multiplayer connections cannot have widget owners");

        auto& listeners = signal.mListeners;
        std::erase_if(listeners, [](const auto& listener) { return !*listener; });
        if (listeners.size() >= 256)
            throw std::runtime_error("Multiplayer event listener limit reached");

        auto listener = std::make_shared<Callback>(lua, 2);
        pushUserdata(lua, connectionType, Connection(listener));
        listeners.push_back(std::move(listener));
        return 1;
    }

    int Signal::disconnect(lua_State* lua)
    {
        auto* connection = static_cast<Connection*>(luaL_checkudata(lua, 1, connectionType));
        if (auto listener = connection->lock())
            *listener = {};
        return 0;
    }

    void Signal::emit(lua_State* lua, Argument argument)
    {
        // A callback can add listeners or disconnect itself and later listeners during dispatch.
        const auto listeners = mListeners;
        for (const auto& listener : listeners)
        {
            if (!*listener)
                continue;
            try
            {
                runProtected(lua, [&](lua_State* state) {
                    listener->push(state);
                    if (const auto* seconds = std::get_if<double>(&argument))
                        lua_pushnumber(state, *seconds);
                    else if (const auto* text = std::get_if<std::string_view>(&argument))
                        pushString(state, *text);
                    call(state, std::holds_alternative<std::monostate>(argument) ? 0 : 1, 0);
                });
            }
            catch (const std::exception& e)
            {
                *listener = {};
                Log(Debug::Error) << "Multiplayer Luau callback disconnected: " << e.what();
            }
        }
    }
}
