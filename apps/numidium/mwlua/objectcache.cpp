#include "object.hpp"

#include "collectionbindings.hpp"
#include "localscripts.hpp"

#include <array>
#include <bit>

namespace MWLua
{
    namespace
    {
        enum CacheSlot
        {
            LocalObjects,
            GlobalObjects,
            LocalCells,
            GlobalCells,
            SlotCount
        };

        // Registry-local keys avoid cross-state references.
        const char sSlotKeys[SlotCount] = {};

        void* slotKey(CacheSlot slot)
        {
            return const_cast<char*>(&sSlotKeys[slot]);
        }

        void pushCacheTable(lua_State* state, CacheSlot slot)
        {
            lua_pushlightuserdata(state, slotKey(slot));
            lua_rawget(state, LUA_REGISTRYINDEX);
            if (lua_istable(state, -1))
                return;
            lua_pop(state, 1);

            lua_newtable(state);
            lua_createtable(state, 0, 1);
            lua_pushliteral(state, "v");
            lua_setfield(state, -2, "__mode");
            lua_setmetatable(state, -2);
            lua_pushlightuserdata(state, slotKey(slot));
            lua_pushvalue(state, -2);
            lua_rawset(state, LUA_REGISTRYINDEX);
        }

        void pushKey(lua_State* state, const ObjectId& key)
        {
            static_assert(sizeof(ObjectId) == sizeof(key.mIndex) + sizeof(key.mContentFile));
            const auto bytes = std::bit_cast<std::array<char, sizeof(ObjectId)>>(key);
            lua_pushlstring(state, bytes.data(), bytes.size());
        }

        // Cell addresses stay unique until cache clearing.
        void pushKey(lua_State* state, const MWWorld::CellStore* key)
        {
            lua_pushlightuserdata(state, const_cast<MWWorld::CellStore*>(key));
        }

        template <class T, class Key>
        int pushCached(lua_State* state, const T& value, CacheSlot slot, Key key, const char* type)
        {
            pushCacheTable(state, slot);
            pushKey(state, key);
            lua_rawget(state, -2);
            if (!lua_isnil(state, -1))
            {
                lua_remove(state, -2); // drop the table, leave the cached object
                return 1;
            }
            lua_pop(state, 1); // the nil
            luaL_newmetatable(state, type);
            lua_pop(state, 1);
            LuaUtil::Binding::pushUserdata(state, type, value);
            pushKey(state, key);
            lua_pushvalue(state, -2);
            lua_rawset(state, -4); // table[key] = object
            lua_remove(state, -2); // drop the table
            return 1;
        }
    }

    int pushCachedObject(lua_State* state, const LObject& value)
    {
        return pushCached(state, value, LocalObjects, value.id(), localObjectType);
    }

    int pushCachedObject(lua_State* state, const GObject& value)
    {
        return pushCached(state, value, GlobalObjects, value.id(), globalObjectType);
    }

    int pushCachedObject(lua_State* state, const LCell& value)
    {
        return pushCached(state, value, LocalCells, value.mStore, localCellType);
    }

    int pushCachedObject(lua_State* state, const GCell& value)
    {
        return pushCached(state, value, GlobalCells, value.mStore, globalCellType);
    }

    Object* readGameObject(lua_State* lua, int index)
    {
        if (auto* value = testUserdata(lua, index, localObjectType))
            return static_cast<LObject*>(value);
        if (auto* value = testUserdata(lua, index, globalObjectType))
            return static_cast<GObject*>(value);
        if (const auto value = readSelfHandle(lua, index))
            return *value;
        return nullptr;
    }

    std::shared_ptr<SelfObject*> readSelfHandle(lua_State* lua, int index)
    {
        if (const auto* value
            = static_cast<const std::shared_ptr<SelfObject*>*>(testUserdata(lua, index, selfObjectType)))
            return *value;
        return {};
    }

    LCell* readLocalCell(lua_State* lua, int index)
    {
        return static_cast<LCell*>(testUserdata(lua, index, localCellType));
    }

    GCell* readGlobalCell(lua_State* lua, int index)
    {
        return static_cast<GCell*>(testUserdata(lua, index, globalCellType));
    }

    // Prevent reused cell addresses from aliasing.
    void clearObjectCaches(lua_State* state)
    {
        for (int slot = 0; slot < SlotCount; ++slot)
        {
            lua_pushlightuserdata(state, slotKey(static_cast<CacheSlot>(slot)));
            lua_pushnil(state);
            lua_rawset(state, LUA_REGISTRYINDEX);
        }
    }
}
