#ifndef COMPONENTS_LUA_BINDING_H
#define COMPONENTS_LUA_BINDING_H

#include <lua.h>
#include <lualib.h>

#include <cmath>
#include <exception>
#include <format>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace LuaUtil::Binding
{
    class StackGuard
    {
    public:
        explicit StackGuard(lua_State* lua)
            : mLua(lua)
            , mTop(lua_gettop(lua))
        {
        }

        StackGuard(const StackGuard&) = delete;
        StackGuard& operator=(const StackGuard&) = delete;
        ~StackGuard() { lua_settop(mLua, mTop); }

    private:
        lua_State* mLua;
        int mTop;
    };

    // References must be destroyed before their VM. A value may be captured from a coroutine and used on another
    // thread belonging to the same VM.
    class RegistryRef
    {
    public:
        RegistryRef() = default;
        RegistryRef(lua_State* lua, int index);
        ~RegistryRef();

        RegistryRef(const RegistryRef&) = delete;
        RegistryRef& operator=(const RegistryRef&) = delete;
        RegistryRef(RegistryRef&& other) noexcept;
        RegistryRef& operator=(RegistryRef&& other) noexcept;

        explicit operator bool() const { return mRef >= 0; }
        lua_State* state() const { return mMainThread; }
        void push(lua_State* lua) const;

    private:
        void reset() noexcept;

        lua_State* mMainThread = nullptr;
        const void* mRegistry = nullptr;
        int mRef = -1;
    };

    void loadText(lua_State* lua, std::string_view source, const char* name);
    void loadBytecode(lua_State* lua, std::string_view bytecode, const char* name);
    std::string compile(std::string_view source);

    void call(lua_State* lua, int args, int results);
    void protectedCall(lua_State* lua, void (*fn)(lua_State*, void*), void* data);

    inline int absoluteIndex(lua_State* lua, int index)
    {
        return index < 0 && index > LUA_REGISTRYINDEX ? lua_gettop(lua) + index + 1 : index;
    }

    inline void* testUserdata(lua_State* lua, int index, const char* type)
    {
        if (lua_type(lua, index) != LUA_TUSERDATA)
            return nullptr;
        void* value = lua_touserdata(lua, index);
        if (!lua_getmetatable(lua, index))
            return nullptr;
        luaL_getmetatable(lua, type);
        const bool matches = lua_rawequal(lua, -1, -2);
        lua_pop(lua, 2);
        return matches ? value : nullptr;
    }

    inline void pushString(lua_State* lua, std::string_view value)
    {
        lua_pushlstring(lua, value.data(), value.size());
    }

    inline std::string_view checkString(lua_State* lua, int index)
    {
        if (lua_type(lua, index) != LUA_TSTRING)
            throw std::runtime_error(std::format(
                "bad argument #{} (string expected, got {})", index, lua_typename(lua, lua_type(lua, index))));
        std::size_t size = 0;
        const char* data = lua_tolstring(lua, index, &size);
        return { data, size };
    }

    inline lua_Number checkNumber(lua_State* lua, int index)
    {
        if (lua_type(lua, index) != LUA_TNUMBER)
            throw std::runtime_error(std::format(
                "bad argument #{} (number expected, got {})", index, lua_typename(lua, lua_type(lua, index))));
        return lua_tonumber(lua, index);
    }

    inline bool checkBoolean(lua_State* lua, int index)
    {
        if (!lua_isboolean(lua, index))
            throw std::runtime_error(std::format("bad argument #{} (boolean expected)", index));
        return lua_toboolean(lua, index);
    }

    template <class T = int>
    T checkInteger(lua_State* lua, int index)
    {
        static_assert(std::is_integral_v<T>);
        const auto value = checkNumber(lua, index);
        const auto limit = std::ldexp(lua_Number{ 1 }, std::numeric_limits<T>::digits);
        if (!(value >= (std::is_signed_v<T> ? -limit : 0) && value < limit) || std::trunc(value) != value)
            throw std::runtime_error(std::format("bad argument #{} (integer expected)", index));
        return static_cast<T>(value);
    }

    template <int (*Function)(lua_State*)>
    void pushFunction(lua_State* lua, int upvalues = 0)
    {
        // The C++ Luau VM handles native exceptions in its protected call.
        lua_pushcclosure(lua, Function, nullptr, upvalues);
    }

    // The table is at the top of the stack before the closure's upvalues.
    template <int (*Function)(lua_State*)>
    void setFunction(lua_State* lua, const char* name, int upvalues = 0)
    {
        pushFunction<Function>(lua, upvalues);
        lua_setfield(lua, -2, name);
    }

    template <class T>
    void pushUserdata(lua_State* lua, const char* metatable, T value)
    {
        static_assert(std::is_nothrow_move_constructible_v<T>);
        luaL_getmetatable(lua, metatable);
        void* storage = lua_newuserdatadtor(
            lua, sizeof(T), [](lua_State*, void* data) { std::destroy_at(static_cast<T*>(data)); });
        std::construct_at(static_cast<T*>(storage), std::move(value));
        lua_insert(lua, -2);
        lua_setmetatable(lua, -2);
    }
}

#endif
