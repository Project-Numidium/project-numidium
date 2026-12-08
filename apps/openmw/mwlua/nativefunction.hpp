#ifndef MWLUA_NATIVEFUNCTION_H
#define MWLUA_NATIVEFUNCTION_H

#include "localscripts.hpp"
#include "object.hpp"

#include <components/lua/binding.hpp>
#include <components/lua/readonly.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/misc/finitevalues.hpp>

#include <functional>
#include <tuple>
#include <typeinfo>
#include <variant>

namespace MWLua::Native
{
    using namespace LuaUtil::Binding;

    template <class T>
    struct Optional : std::false_type
    {
    };
    template <class T>
    struct Optional<std::optional<T>> : std::true_type
    {
        using Value = T;
    };

    template <class T>
    inline constexpr bool isUserdata = false;

    template <class T>
    void pushUsertype(lua_State* lua, T value)
    {
        pushUserdata(lua, typeid(T).name(), std::move(value));
    }

    template <class... Types>
    void push(lua_State* lua, const std::variant<Types...>& value);

    struct Value;
    struct Table;

    template <class T>
    decltype(auto) read(lua_State* lua, int index)
    {
        if constexpr (Optional<T>::value)
        {
            if (lua_isnoneornil(lua, index))
                return T{};
            return T(read<typename Optional<T>::Value>(lua, index));
        }
        else if constexpr (std::is_same_v<T, Value> || std::is_same_v<T, Table>)
            return T(lua, index);
        else if constexpr (std::is_same_v<T, std::string> || std::is_same_v<T, std::string_view>)
            return T(checkString(lua, index));
        else if constexpr (std::is_same_v<T, bool>)
            return checkBoolean(lua, index);
        else if constexpr (std::is_integral_v<T>)
            return checkInteger<T>(lua, index);
        else if constexpr (std::is_enum_v<T>)
            return static_cast<T>(checkInteger<std::underlying_type_t<T>>(lua, index));
        else if constexpr (std::is_floating_point_v<T>)
            return static_cast<T>(checkNumber(lua, index));
        else if constexpr (std::is_same_v<T, Misc::FiniteFloat>)
            return T(static_cast<float>(checkNumber(lua, index)));
        else if constexpr (std::is_same_v<T, Misc::FiniteDouble>)
            return T(checkNumber(lua, index));
        else if constexpr (std::is_same_v<T, SelfObject>)
        {
            auto handle = readSelfHandle(lua, index);
            if (!handle || !*handle)
                throw std::runtime_error("Expected the attached script object");
            return **handle;
        }
        else if constexpr (isUserdata<T>)
            return *static_cast<T*>(luaL_checkudata(lua, index, typeid(T).name()));
        else if constexpr (std::is_base_of_v<Object, T>)
            return checkObjectOrCell<T>(lua, index);
        else
        {
            auto value = LuaUtil::readMathValue<T>(lua, index);
            if (!value)
                throw std::runtime_error("Invalid Lua value type");
            return T(std::move(*value));
        }
    }

    struct Value
    {
        lua_State* lua;
        int index;
        Value(lua_State* state, int slot)
            : lua(state)
            , index(absoluteIndex(state, slot))
        {
        }
        bool isNil() const { return lua_isnoneornil(lua, index); }

        template <class T>
        decltype(auto) as() const
        {
            return read<T>(lua, index);
        }
    };

    struct Table : Value
    {
        Table(lua_State* lua, int index)
            : Value(lua, index)
        {
            if (!lua_istable(lua, index))
                throw std::runtime_error("Expected a Lua table");
        }

        void withField(const char* key, auto fn) const
        {
            StackGuard guard(lua);
            lua_getfield(lua, index, key);
            if (!lua_isnil(lua, -1))
                fn(Value(lua, -1));
        }

        bool empty() const
        {
            StackGuard guard(lua);
            lua_pushnil(lua);
            return lua_next(lua, index) == 0;
        }

        void forEach(auto fn) const
        {
            StackGuard guard(lua);
            lua_pushnil(lua);
            while (lua_next(lua, index))
            {
                fn(Value(lua, -2), Value(lua, -1));
                lua_pop(lua, 1);
            }
        }

        template <class T>
        T get(const char* key) const
        {
            StackGuard guard(lua);
            lua_getfield(lua, index, key);
            return read<T>(lua, -1);
        }

        template <class T>
        T get_or(const char* key, T fallback) const
        {
            StackGuard guard(lua);
            lua_getfield(lua, index, key);
            if (lua_isnil(lua, -1))
                return fallback;
            return read<T>(lua, -1);
        }
    };

    template <class T>
    void push(lua_State* lua, const T& value)
    {
        if constexpr (Optional<T>::value)
        {
            if (value)
                push(lua, *value);
            else
                lua_pushnil(lua);
        }
        else if constexpr (std::is_same_v<T, bool>)
            lua_pushboolean(lua, value);
        else if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>)
            lua_pushnumber(lua, static_cast<lua_Number>(value));
        else if constexpr (std::is_convertible_v<T, std::string_view>)
            pushString(lua, value);
        else if constexpr (std::is_same_v<T, ESM::RefId>)
            LuaUtil::pushRefId(lua, value);
        else if constexpr (std::is_same_v<T, GObject> || std::is_same_v<T, LObject> || std::is_same_v<T, GCell>
            || std::is_same_v<T, LCell>)
            pushCachedObject(lua, value);
        else if constexpr (std::is_same_v<T, GObjectList> || std::is_same_v<T, LObjectList>)
            pushObjectList(lua, value);
        else if constexpr (isUserdata<T>)
        {
            if constexpr (std::is_pointer_v<T>)
            {
                if (!value)
                {
                    lua_pushnil(lua);
                    return;
                }
            }
            pushUsertype(lua, value);
        }
        else if constexpr (requires { pushNativeValue(lua, value); })
            pushNativeValue(lua, value);
        else
            LuaUtil::pushMathValue(lua, value);
    }

    template <class... Types>
    void push(lua_State* lua, const std::variant<Types...>& value)
    {
        std::visit([lua](const auto& entry) { push(lua, entry); }, value);
    }

    template <class T>
    void setField(lua_State* lua, int index, const char* name, const T& value)
    {
        index = absoluteIndex(lua, index);
        push(lua, value);
        lua_setfield(lua, index, name);
    }

    template <class Lambda, class R, class... Args, size_t... Index>
    int callFunction(lua_State* lua, const Lambda& fn, R (Lambda::*)(Args...) const, std::index_sequence<Index...>)
    {
        std::tuple<decltype(read<std::remove_cvref_t<Args>>(lua, 1))...> args{ read<std::remove_cvref_t<Args>>(
            lua, static_cast<int>(Index + 1))... };
        if constexpr (std::is_void_v<R>)
        {
            std::apply(fn, std::move(args));
            return 0;
        }
        else
        {
            push(lua, std::apply(fn, std::move(args)));
            return 1;
        }
    }

    template <class Lambda, class R, class... Args>
    int callFunction(lua_State* lua, const Lambda& fn, R (Lambda::*signature)(Args...) const)
    {
        return callFunction(lua, fn, signature, std::index_sequence_for<Args...>{});
    }

    template <class Lambda>
    void bind(lua_State* lua, const char* name, Lambda fn)
    {
        const char* type = typeid(Lambda).name();
        luaL_newmetatable(lua, type);
        lua_pop(lua, 1);
        pushUserdata(lua, type, std::move(fn));
        setFunction<+[](lua_State* state) -> int {
            const auto& callback = *static_cast<const Lambda*>(lua_touserdata(state, lua_upvalueindex(1)));
            return callFunction(state, callback, &Lambda::operator());
        }>(lua, name, 1);
    }

    template <class T>
    class Properties
    {
    public:
        explicit Properties(lua_State* lua)
            : mLua(lua)
        {
            luaL_newmetatable(lua, typeid(T).name());
            lua_newtable(lua);
            mGetters = lua_gettop(lua);
            lua_newtable(lua);
            lua_newtable(lua);
        }

        template <class Getter, class Setter = std::nullptr_t>
        void add(std::string_view key, Getter get, Setter set = nullptr)
        {
            const std::string name(key);
            lua_pushvalue(mLua, mGetters);
            bind(mLua, name.c_str(), std::move(get));
            lua_pop(mLua, 1);
            if constexpr (!std::is_same_v<Setter, std::nullptr_t>)
            {
                lua_pushvalue(mLua, mGetters + 1);
                bind(mLua, name.c_str(), std::move(set));
                lua_pop(mLua, 1);
            }
        }

        template <class Function>
        void method(const char* name, Function function)
        {
            bind(mLua, name, std::move(function));
        }

        template <class Function>
        void setMeta(const char* name, Function function)
        {
            lua_pushvalue(mLua, mGetters - 1);
            bind(mLua, name, std::move(function));
            lua_pop(mLua, 1);
        }

        void finish()
        {
            lua_pushvalue(mLua, mGetters);
            lua_pushvalue(mLua, mGetters + 2);
            pushFunction<+[](lua_State* state) -> int {
                lua_pushvalue(state, 2);
                lua_rawget(state, lua_upvalueindex(1));
                if (lua_isnil(state, -1))
                {
                    lua_pushvalue(state, 2);
                    lua_rawget(state, lua_upvalueindex(2));
                    return 1;
                }
                lua_pushvalue(state, 1);
                call(state, 1, 1);
                return 1;
            }>(mLua, 2);
            lua_setfield(mLua, mGetters - 1, "__index");
            lua_pushvalue(mLua, mGetters + 1);
            pushFunction<+[](lua_State* state) -> int {
                lua_pushvalue(state, 2);
                lua_rawget(state, lua_upvalueindex(1));
                if (lua_isnil(state, -1))
                    throw std::runtime_error("Unknown or read-only property");
                lua_pushvalue(state, 1);
                lua_pushvalue(state, 3);
                call(state, 2, 0);
                return 0;
            }>(mLua, 1);
            lua_setfield(mLua, mGetters - 1, "__newindex");
            lua_pop(mLua, 4);
        }

    private:
        lua_State* mLua;
        int mGetters;
    };

    template <class T = int>
    void constants(lua_State* lua, const char* name, std::initializer_list<std::pair<const char*, T>> entries)
    {
        lua_createtable(lua, 0, static_cast<int>(entries.size()));
        for (const auto& [key, value] : entries)
        {
            push(lua, value);
            lua_setfield(lua, -2, key);
        }
        LuaUtil::wrapReadOnly(lua, true);
        lua_setfield(lua, -2, name);
    }
}

#endif
