#ifndef MWLUA_RECORDVALUE_H
#define MWLUA_RECORDVALUE_H

#include <memory>
#include <typeinfo>

#include <components/lua/binding.hpp>

#include "collectionbindings.hpp"

namespace MWLua
{
    template <class T>
    struct MutableRecord;

    // The read-only view points into the store. Drafts use the same metatable and carry their own record.
    template <class T>
    struct RecordValue
    {
        const T* mRecord;
        std::unique_ptr<T> mDraft;
    };

    template <class T>
    const T* readNativeRecord(lua_State* lua, int index)
    {
        const auto* value = static_cast<const RecordValue<T>*>(testUserdata(lua, index, typeid(RecordValue<T>).name()));
        return value ? value->mRecord : nullptr;
    }

    template <class T>
    void pushNativeRecord(lua_State* lua, const T* record)
    {
        if (record)
            LuaUtil::Binding::pushUserdata(lua, typeid(RecordValue<T>).name(), RecordValue<T>{ record, nullptr });
        else
            lua_pushnil(lua);
    }

    template <class T>
    void pushDraft(lua_State* lua, T record)
    {
        auto draft = std::make_unique<T>(std::move(record));
        const auto* view = draft.get();
        LuaUtil::Binding::pushUserdata(lua, typeid(RecordValue<T>).name(), RecordValue<T>{ view, std::move(draft) });
    }

    template <class T>
    MutableRecord<T>* readMutableRecord(lua_State* lua, int index)
    {
        return static_cast<MutableRecord<T>*>(testUserdata(lua, index, typeid(MutableRecord<T>).name()));
    }

    template <class T>
    void pushMutableRecord(lua_State* lua, MutableRecord<T> record)
    {
        LuaUtil::Binding::pushUserdata(lua, typeid(MutableRecord<T>).name(), std::move(record));
    }
}

#endif
