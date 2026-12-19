#include "callback.hpp"

#include "scriptscontainer.hpp"
#include "util.hpp"

namespace LuaUtil
{
    namespace
    {
        constexpr char timerTypeName[] = "Numidium.TimerCallback";
        constexpr char clocksTypeName[] = "Numidium.AsyncClocks";
        char asyncMarker;

        struct Clocks
        {
            std::function<double()> mSimulationTime;
            std::function<double()> mGameTime;
        };

        struct TimerCallback
        {
            ScriptId mId;
            std::string mName;
        };

        bool pushHiddenData(lua_State* lua, int index)
        {
            if (lua_type(lua, index) != LUA_TUSERDATA || !lua_getmetatable(lua, index))
                return false;
            lua_getfield(lua, -1, "_marker");
            const bool matches = lua_touserdata(lua, -1) == &asyncMarker;
            lua_pop(lua, 1);
            if (matches)
            {
                lua_getfield(lua, -1, "_hidden");
                lua_remove(lua, -2);
                return true;
            }
            lua_pop(lua, 1);
            return false;
        }

        ScriptId checkedScript(lua_State* lua)
        {
            if (!pushHiddenData(lua, 1))
                throw std::runtime_error("Expected an async package");
            const auto id = readScriptId(lua, -1);
            lua_pop(lua, 1);
            if (!id || !id->mContainer)
                throw std::runtime_error("Script doesn't exist");
            return *id;
        }

        void requireFunction(lua_State* lua, int index)
        {
            if (lua_type(lua, index) != LUA_TFUNCTION)
                throw std::runtime_error("Expected a callback function");
        }

        template <ScriptsContainer::TimerType Type>
        double timerTime(lua_State* lua)
        {
            const double delay = Binding::checkNumber(lua, 2);
            if constexpr (Type == ScriptsContainer::TimerType::REAL_TIME)
                return getRealTime() + delay;
            else
            {
                const auto& clocks = *static_cast<const Clocks*>(lua_touserdata(lua, lua_upvalueindex(1)));
                if constexpr (Type == ScriptsContainer::TimerType::GAME_TIME)
                    return clocks.mGameTime() + delay;
                else
                    return clocks.mSimulationTime() + delay;
            }
        }

        template <ScriptsContainer::TimerType Type, bool Saved>
        int startTimer(lua_State* lua)
        {
            const auto id = checkedScript(lua);
            const double time = timerTime<Type>(lua);
            if constexpr (Saved)
            {
                const auto& timer = *static_cast<const TimerCallback*>(luaL_checkudata(lua, 3, timerTypeName));
                timer.mId.mContainer->setupSerializableTimer(Type, time, timer.mId.mIndex, timer.mName, lua, 4);
            }
            else
            {
                requireFunction(lua, 3);
                id.mContainer->setupUnsavableTimer(Type, time, id.mIndex, Binding::RegistryRef(lua, 3));
            }
            return 0;
        }

        int registerTimer(lua_State* lua)
        {
            const auto id = checkedScript(lua);
            const auto name = Binding::checkString(lua, 2);
            requireFunction(lua, 3);
            id.mContainer->registerTimerCallback(id.mIndex, name, Binding::RegistryRef(lua, 3));
            Binding::pushUserdata(lua, timerTypeName, TimerCallback{ id, std::string(name) });
            return 1;
        }

        int invokeCallback(lua_State* lua)
        {
            auto callback = Callback::fromLua(lua, 1);
            callback.invoke(lua, lua_gettop(lua) - 1);
            return 1;
        }

        int makeCallback(lua_State* lua)
        {
            if (!pushHiddenData(lua, 1))
                throw std::runtime_error("Expected an async package");
            lua_pop(lua, 1);
            requireFunction(lua, 2);
            lua_createtable(lua, 2, 0);
            lua_pushvalue(lua, 2);
            lua_rawseti(lua, -2, 1);
            lua_pushvalue(lua, 1);
            lua_rawseti(lua, -2, 2);
            lua_pushvalue(lua, lua_upvalueindex(1));
            lua_setmetatable(lua, -2);
            return 1;
        }

        int makeAsyncPackage(lua_State* lua)
        {
            if (lua_type(lua, 1) != LUA_TTABLE)
                throw std::runtime_error("Expected script data for the async package");
            lua_newuserdata(lua, 0);
            lua_createtable(lua, 0, 3);
            lua_pushlightuserdata(lua, &asyncMarker);
            lua_setfield(lua, -2, "_marker");
            lua_pushvalue(lua, 1);
            lua_setfield(lua, -2, "_hidden");
            lua_pushvalue(lua, lua_upvalueindex(1));
            lua_setfield(lua, -2, "__index");
            lua_setmetatable(lua, -2);
            return 1;
        }
    }

    Callback Callback::capture(lua_State* lua, int function, int hiddenData)
    {
        requireFunction(lua, function);
        Callback callback;
        callback.mData = std::make_shared<Data>(
            Data{ Binding::RegistryRef(lua, function), Binding::RegistryRef(lua, hiddenData) });
        return callback;
    }

    bool Callback::isLuaCallback(lua_State* lua, int index)
    {
        if (!lua_istable(lua, index) || !lua_getmetatable(lua, index))
            return false;
        lua_pushliteral(lua, "isCallback");
        lua_rawget(lua, -2);
        const bool result = lua_isboolean(lua, -1) && lua_toboolean(lua, -1);
        lua_pop(lua, 2);
        return result;
    }

    Callback Callback::fromLua(lua_State* lua, int index)
    {
        if (lua_type(lua, index) != LUA_TTABLE)
            throw std::domain_error("Expected an async:callback, received a table");
        index = Binding::absoluteIndex(lua, index);
        lua_rawgeti(lua, index, 1);
        lua_rawgeti(lua, index, 2);
        if (lua_type(lua, -2) != LUA_TFUNCTION || !pushHiddenData(lua, -1))
        {
            lua_pop(lua, 2);
            throw std::domain_error("Expected an async:callback, received a table");
        }
        auto callback = capture(lua, -3, -1);
        lua_pop(lua, 3);
        return callback;
    }

    bool Callback::isValid() const
    {
        if (!mData)
            return false;
        lua_State* lua = mData->mFunction.state();
        mData->mHiddenData.push(lua);
        const bool valid = readScriptId(lua, -1).has_value();
        lua_pop(lua, 1);
        return valid;
    }

    void Callback::invoke(lua_State* lua, int args) const
    {
        const int base = lua_gettop(lua) - args;
        if (mData)
        {
            mData->mHiddenData.push(lua);
            const auto id = readScriptId(lua, -1);
            if (id)
            {
                lua_pop(lua, 1);
                mData->mFunction.push(lua);
                lua_insert(lua, base + 1);
                LuaState::callScript(*id, lua, args, 1);
                return;
            }
            lua_getfield(lua, -1, "_name");
            const char* name = lua_tostring(lua, -1);
            Log(Debug::Debug) << "Ignored callback to the removed script " << (name ? name : "");
        }
        lua_settop(lua, base);
        lua_pushnil(lua);
    }

    void Callback::notifyStorage(std::string_view section, std::optional<std::string_view> key) const
    {
        if (!mData)
            return;
        lua_State* lua = mData->mFunction.state();
        const int top = lua_gettop(lua);
        try
        {
            Binding::pushString(lua, section);
            if (key)
                Binding::pushString(lua, *key);
            else
                lua_pushnil(lua);
            invoke(lua, 2);
        }
        catch (const std::exception& e)
        {
            Log(Debug::Error) << "Error in callback: " << e.what();
        }
        lua_settop(lua, top);
    }

    void pushAsyncInitializer(lua_State* lua, std::function<double()> simulationTime, std::function<double()> gameTime)
    {
        luaL_newmetatable(lua, clocksTypeName);
        lua_pop(lua, 1);
        luaL_newmetatable(lua, timerTypeName);
        lua_pop(lua, 1);

        lua_newtable(lua);
        const int methods = lua_gettop(lua);
        Binding::pushUserdata(lua, clocksTypeName, Clocks{ std::move(simulationTime), std::move(gameTime) });
        const int clocks = lua_gettop(lua);
        using Type = ScriptsContainer::TimerType;
        const auto timer = [lua, methods, clocks]<Type T, bool Saved>(const char* name) {
            lua_pushvalue(lua, clocks);
            Binding::pushFunction<startTimer<T, Saved>>(lua, 1);
            lua_setfield(lua, methods, name);
        };
        timer.template operator()<Type::SIMULATION_TIME, true>("newSimulationTimer");
        timer.template operator()<Type::GAME_TIME, true>("newGameTimer");
        timer.template operator()<Type::REAL_TIME, true>("newRealTimeTimer");
        timer.template operator()<Type::SIMULATION_TIME, false>("newUnsavableSimulationTimer");
        timer.template operator()<Type::GAME_TIME, false>("newUnsavableGameTimer");
        timer.template operator()<Type::REAL_TIME, false>("newUnsavableRealTimeTimer");
        lua_pop(lua, 1);
        Binding::setFunction<registerTimer>(lua, "registerTimerCallback");
        lua_newtable(lua);
        Binding::setFunction<invokeCallback>(lua, "__call");
        Binding::setFunction<+[](lua_State* l) -> int {
            lua_pushliteral(l, "Callback");
            return 1;
        }>(lua, "__tostring");
        lua_pushboolean(lua, false);
        lua_setfield(lua, -2, "__metatable");
        lua_pushboolean(lua, true);
        lua_setfield(lua, -2, "isCallback");
        Binding::setFunction<makeCallback>(lua, "callback", 1);
        Binding::pushFunction<makeAsyncPackage>(lua, 1);
    }
}
