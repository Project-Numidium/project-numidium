#include "binding.hpp"

#include <luacode.h>

#include <cstdlib>
#include <string>
#include <utility>

namespace LuaUtil::Binding
{
    namespace
    {

        struct ProtectedCall
        {
            void (*mFn)(lua_State*, void*);
            void* mData;
        };

        int callHost(lua_State* lua)
        {
            const auto& call = *static_cast<ProtectedCall*>(lua_touserdata(lua, 1));
            call.mFn(lua, call.mData);
            return 0;
        }
    }

    RegistryRef::RegistryRef(lua_State* lua, int index)
    {
        if (lua_isnoneornil(lua, index))
            return;
        if (!lua_checkstack(lua, 2))
            throw std::runtime_error("not enough Lua stack space to retain a value");
        mMainThread = lua_mainthread(lua);
        mRegistry = lua_topointer(lua, LUA_REGISTRYINDEX);
        mRef = lua_ref(lua, index);
    }

    RegistryRef::~RegistryRef()
    {
        reset();
    }

    RegistryRef::RegistryRef(RegistryRef&& other) noexcept
        : mMainThread(std::exchange(other.mMainThread, nullptr))
        , mRegistry(std::exchange(other.mRegistry, nullptr))
        , mRef(std::exchange(other.mRef, -1))
    {
    }

    RegistryRef& RegistryRef::operator=(RegistryRef&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            mMainThread = std::exchange(other.mMainThread, nullptr);
            mRegistry = std::exchange(other.mRegistry, nullptr);
            mRef = std::exchange(other.mRef, -1);
        }
        return *this;
    }

    void RegistryRef::reset() noexcept
    {
        if (!*this)
            return;
        lua_unref(mMainThread, mRef);
    }

    void RegistryRef::push(lua_State* lua) const
    {
        if (!*this)
        {
            lua_pushnil(lua);
            return;
        }
        if (lua_topointer(lua, LUA_REGISTRYINDEX) != mRegistry)
            throw std::logic_error("Cannot push a Lua reference into a different VM");
        lua_rawgeti(lua, LUA_REGISTRYINDEX, mRef);
    }

    namespace
    {
        void checkLoad(lua_State* lua, int status)
        {
            if (status == LUA_OK)
                return;
            const char* message = lua_tostring(lua, -1);
            const std::string error = message ? message : "failed to load chunk";
            lua_pop(lua, 1);
            throw std::runtime_error("Lua error: " + error);
        }
    }

    std::string compile(std::string_view source)
    {
        size_t size = 0;
        const std::unique_ptr<char, decltype(&std::free)> bytecode(
            luau_compile(source.data(), source.size(), nullptr, &size), &std::free);
        if (!bytecode)
            throw std::bad_alloc();
        return std::string(bytecode.get(), size);
    }

    void loadText(lua_State* lua, std::string_view source, const char* name)
    {
        loadBytecode(lua, compile(source), name);
    }

    void loadBytecode(lua_State* lua, std::string_view bytecode, const char* name)
    {
        checkLoad(lua, luau_load(lua, name, bytecode.data(), bytecode.size(), 0));
    }

    void call(lua_State* lua, int args, int results)
    {
        const int status = lua_pcall(lua, args, results, 0);
        if (status == LUA_OK)
            return;

        if (status == LUA_ERRRUN && lua_type(lua, -1) == LUA_TSTRING)
        {
            std::size_t size = 0;
            const char* data = lua_tolstring(lua, -1, &size);
            const std::runtime_error error{ std::string(data, size) };
            lua_pop(lua, 1);
            throw error;
        }
        lua_pop(lua, 1);
        if (status == LUA_ERRMEM)
            throw std::runtime_error("Lua error: out of memory");
        throw std::runtime_error("Lua error: " + std::to_string(status));
    }

    void protectedCall(lua_State* lua, void (*fn)(lua_State*, void*), void* data)
    {
        if (!lua_checkstack(lua, 2))
            throw std::runtime_error("Lua error: out of memory");
        ProtectedCall invocation{ fn, data };
        pushFunction<callHost>(lua);
        lua_pushlightuserdata(lua, &invocation);
        call(lua, 1, 0);
    }
}
