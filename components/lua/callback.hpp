#ifndef COMPONENTS_LUA_CALLBACK_H
#define COMPONENTS_LUA_CALLBACK_H

#include "binding.hpp"

#include <functional>
#include <optional>

namespace LuaUtil
{
    void pushAsyncInitializer(lua_State* lua, std::function<double()> simulationTime, std::function<double()> gameTime);

    struct Callback
    {
        static bool isLuaCallback(lua_State* lua, int index);
        static Callback fromLua(lua_State* lua, int index);
        static Callback capture(lua_State* lua, int function, int hiddenData);

        lua_State* state() const { return mData ? mData->mFunction.state() : nullptr; }
        bool isValid() const;
        void invoke(lua_State* lua, int args) const;
        void notifyStorage(std::string_view section, std::optional<std::string_view> key) const;

    private:
        struct Data
        {
            Binding::RegistryRef mFunction;
            Binding::RegistryRef mHiddenData;
        };
        std::shared_ptr<const Data> mData;
    };
}

#endif
