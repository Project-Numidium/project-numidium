#ifndef MWLUA_RECORDSTORE_H
#define MWLUA_RECORDSTORE_H

#include <typeinfo>

struct lua_State;

#include <components/lua/util.hpp>

#include "apps/numidium/mwbase/environment.hpp"
#include "apps/numidium/mwbase/world.hpp"
#include "apps/numidium/mwworld/esmstore.hpp"
#include "apps/numidium/mwworld/store.hpp"

#include "collectionbindings.hpp"
#include "context.hpp"
#include "object.hpp"
#include "recordvalue.hpp"

namespace MWLua
{
    template <class T>
    void pushRecord(lua_State* lua, const T* record)
    {
        pushNativeRecord(lua, record);
    }

    template <class T>
    const T& checkRecord(lua_State* lua, const char* name)
    {
        if (const auto* record = static_cast<const T* const*>(testUserdata(lua, 1, name)))
            return **record;
        throw std::runtime_error(std::string("Expected ") + name);
    }

    template <class StoreT, class T>
    void pushRecordStore(lua_State* lua, const StoreT& store, std::string_view recordName)
    {
        using namespace LuaUtil::Binding;
        const char* type = typeid(StoreT).name();
        if (luaL_newmetatable(lua, type))
        {
            pushString(lua, recordName);
            setFunction<+[](lua_State* state) -> int {
                const auto& value = **static_cast<const StoreT**>(luaL_checkudata(state, 1, typeid(StoreT).name()));
                pushString(
                    state, std::format("{{{} {} records}}", value.getSize(), checkString(state, lua_upvalueindex(1))));
                return 1;
            }>(lua, "__tostring", 1);
            setFunction<+[](lua_State* state) -> int {
                const auto& value = **static_cast<const StoreT**>(luaL_checkudata(state, 1, typeid(StoreT).name()));
                lua_pushnumber(state, static_cast<lua_Number>(value.getSize()));
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& value = **static_cast<const StoreT**>(luaL_checkudata(state, 1, typeid(StoreT).name()));
                pushRecord<T>(state, findRecord(state, 2, value));
                return 1;
            }>(lua, "__index");
            setArrayIteration(lua);
        }
        lua_pop(lua, 1);
        pushUserdata(lua, type, &store);
    }

    template <class T>
    void addRecordFunctionBinding(lua_State* lua, const std::string& recordName = std::string(T::getRecordType()))
    {
        const MWWorld::Store<T>& store = MWBase::Environment::get().getESMStore()->get<T>();

        using StoreT = MWWorld::Store<T>;
        lua_pushlightuserdata(lua, const_cast<StoreT*>(&store));
        LuaUtil::Binding::pushFunction<+[](lua_State* state) -> int {
            const auto& records = *static_cast<const StoreT*>(lua_touserdata(state, lua_upvalueindex(1)));
            if (lua_type(state, 1) == LUA_TSTRING)
                pushRecord<T>(state, findRecord(state, 1, records));
            else
            {
                const auto* object = readGameObject(state, 1);
                if (!object)
                    throw std::runtime_error("Expected a GameObject or record ID");
                pushRecord<T>(state, object->ptr().get<T>()->mBase);
            }
            return 1;
        }>(lua, 1);
        lua_setfield(lua, -2, "record");
        pushRecordStore<StoreT, T>(lua, store, recordName);
        lua_setfield(lua, -2, "records");
    }
}

#endif // MWLUA_RECORDSTORE_H
