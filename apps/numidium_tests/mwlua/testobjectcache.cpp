#include "apps/numidium/mwlua/localscripts.hpp"
#include "apps/numidium/mwlua/object.hpp"
#include "apps/numidium/mwlua/userdataserializer.hpp"

#include <cstddef>
#include <limits>

#include <gtest/gtest.h>

#include <components/lua/luastate.hpp>
#include <components/lua/serialization.hpp>

namespace MWLua
{
    namespace
    {
        // Cache keys never dereference cells.
        MWWorld::CellStore* asCell(std::max_align_t& storage)
        {
            return reinterpret_cast<MWWorld::CellStore*>(&storage);
        }

        template <class T>
        int push(lua_State* lua, const T& value)
        {
            pushCachedObject(lua, value);
            return lua_gettop(lua);
        }

        TEST(MWLuaObjectCacheTest, shouldPushOneUserdataForRepeatedLocalObjects)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            const ObjectId id{ 42, 0 };

            const int first = push(lua, LObject(id));
            const int second = push(lua, LObject(id));

            EXPECT_EQ(lua_topointer(lua, first), lua_topointer(lua, second));
            const int index = first;
            EXPECT_NE(readObjectOrCell<LObject>(lua, index), nullptr);
            EXPECT_EQ(readObjectOrCell<GObject>(lua, index), nullptr);
            EXPECT_EQ(checkObjectOrCell<Object>(lua, index).id(), id);
        }

        TEST(MWLuaObjectCacheTest, shouldPushOneUserdataForRepeatedGlobalObjects)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            const ObjectId id{ 42, 0 };

            const int first = push(lua, GObject(id));
            const int second = push(lua, GObject(id));

            EXPECT_EQ(lua_topointer(lua, first), lua_topointer(lua, second));
        }

        TEST(MWLuaObjectCacheTest, shouldPushDifferentUserdataForDifferentObjectIds)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();

            const int first = push(lua, LObject(ObjectId{ 42, 0 }));
            const int second = push(lua, LObject(ObjectId{ 43, 0 }));

            EXPECT_NE(lua_topointer(lua, first), lua_topointer(lua, second));
        }

        TEST(MWLuaObjectCacheTest, shouldPushDifferentUserdataForIdsDifferingOnlyInContentFile)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();

            const int first = push(lua, LObject(ObjectId{ 42, -1 }));
            const int second = push(lua, LObject(ObjectId{ 42, 0 }));

            EXPECT_NE(lua_topointer(lua, first), lua_topointer(lua, second));
        }

        TEST(MWLuaObjectCacheTest, shouldPreserveAllBitsOfTheCacheKey)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            constexpr int content = std::numeric_limits<int>::max();
            const auto first = push(lua, LObject(ObjectId{ 42, content }));
            const auto second = push(lua, LObject(ObjectId{ 43, content }));
            EXPECT_NE(lua_topointer(lua, first), lua_topointer(lua, second));
        }

        TEST(MWLuaObjectCacheTest, shouldPushDifferentUserdataForALocalAndAGlobalObjectWithOneId)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            const ObjectId id{ 42, 0 };

            const int local = push(lua, LObject(id));
            const int global = push(lua, GObject(id));

            EXPECT_NE(lua_topointer(lua, local), lua_topointer(lua, global));
        }

        TEST(MWLuaObjectCacheTest, shouldPushOneUserdataForRepeatedLocalCells)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            std::max_align_t storage;

            const int first = push(lua, LCell{ asCell(storage) });
            const int second = push(lua, LCell{ asCell(storage) });

            EXPECT_EQ(lua_topointer(lua, first), lua_topointer(lua, second));
        }

        TEST(MWLuaObjectCacheTest, shouldPushOneUserdataForRepeatedGlobalCells)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            std::max_align_t storage;

            const int first = push(lua, GCell{ asCell(storage) });
            const int second = push(lua, GCell{ asCell(storage) });

            EXPECT_EQ(lua_topointer(lua, first), lua_topointer(lua, second));
            const int index = first;
            EXPECT_EQ(readObjectOrCell<LCell>(lua, index), nullptr);
            EXPECT_EQ(checkObjectOrCell<GCell>(lua, index).mStore, asCell(storage));
        }

        TEST(MWLuaObjectCacheTest, shouldPushDifferentUserdataForDifferentCells)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            std::max_align_t storage;
            std::max_align_t otherStorage;

            const int first = push(lua, LCell{ asCell(storage) });
            const int second = push(lua, LCell{ asCell(otherStorage) });

            EXPECT_NE(lua_topointer(lua, first), lua_topointer(lua, second));
        }

        TEST(MWLuaObjectCacheTest, shouldPushDifferentUserdataForALocalAndAGlobalCellWithOneStore)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            std::max_align_t storage;

            const int local = push(lua, LCell{ asCell(storage) });
            const int global = push(lua, GCell{ asCell(storage) });

            EXPECT_NE(lua_topointer(lua, local), lua_topointer(lua, global));
        }

        TEST(MWLuaObjectCacheTest, shouldPushANewUserdataAfterTheCacheIsCleared)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            std::max_align_t storage;

            const int before = push(lua, LCell{ asCell(storage) });
            clearObjectCaches(lua);
            const int after = push(lua, LCell{ asCell(storage) });

            EXPECT_NE(lua_topointer(lua, before), lua_topointer(lua, after));
        }

        TEST(MWLuaObjectCacheTest, shouldNotClearTheCacheOfAnotherLuaState)
        {
            LuaUtil::LuaState clearedState{ nullptr, nullptr };
            LuaUtil::LuaState keptState{ nullptr, nullptr };
            lua_State* cleared = clearedState.unsafeState();
            lua_State* kept = keptState.unsafeState();
            const ObjectId id{ 42, 0 };

            const int clearedBefore = push(cleared, LObject(id));
            const int keptBefore = push(kept, LObject(id));
            clearObjectCaches(cleared);
            const int clearedAfter = push(cleared, LObject(id));
            const int keptAfter = push(kept, LObject(id));

            ASSERT_NE(lua_topointer(cleared, clearedBefore), lua_topointer(cleared, clearedAfter));
            EXPECT_EQ(lua_topointer(kept, keptBefore), lua_topointer(kept, keptAfter));
        }

        // Weak probes do not retain userdata.
        TEST(MWLuaObjectCacheTest, shouldNotKeepAnUnreferencedObjectAlive)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            lua_newtable(lua);
            lua_newtable(lua);
            lua_pushliteral(lua, "v");
            lua_setfield(lua, -2, "__mode");
            lua_setmetatable(lua, -2);

            push(lua, LObject(ObjectId{ 42, 0 }));
            lua_rawseti(lua, -2, 1);
            lua_gc(lua, LUA_GCCOLLECT, 0);
            lua_gc(lua, LUA_GCCOLLECT, 0);

            lua_rawgeti(lua, -1, 1);
            EXPECT_TRUE(lua_isnil(lua, -1));
        }

        TEST(MWLuaObjectCacheTest, objectListsUseTheVersionZeroSaveFormat)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            const ObjectId id{ 0x12345678, 2 };
            const auto global = createUserdataSerializer(false, nullptr);
            pushObjectList(lua, GObjectList{ std::make_shared<std::vector<ObjectId>>(1, id) });
            const auto* list = readObjectList<GObject>(lua, -1);
            ASSERT_NE(list, nullptr);
            EXPECT_EQ(readObjectList<LObject>(lua, -1), nullptr);
            EXPECT_EQ(list->mIds->front(), id);
            constexpr std::string_view fixture{
                "\x00\xC6"
                "objlist"
                "\x78\x56\x34\x12\x02\x00\x00\x00",
                17
            };
            EXPECT_EQ(LuaUtil::serialize(lua, -1, global.get()), fixture);
            lua_pop(lua, 1);

            std::map<int, int> mapping{ { 2, 9 } };
            const auto local = createUserdataSerializer(true, &mapping);
            LuaUtil::pushDeserialized(lua, fixture, local.get());
            list = readObjectList<GObject>(lua, -1);
            EXPECT_EQ(list, nullptr);
            const auto* localList = readObjectList<LObject>(lua, -1);
            ASSERT_NE(localList, nullptr);
            ASSERT_EQ(localList->mIds->size(), 1);
            EXPECT_EQ(localList->mIds->front(), (ObjectId{ 0x12345678, 9 }));
            lua_pop(lua, 1);
        }

        TEST(MWLuaObjectCacheTest, objectReferencesUseTheVersionZeroSaveFormat)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            const ObjectId id{ 0x12345678, 2 };
            const auto global = createUserdataSerializer(false, nullptr);
            pushCachedObject(lua, GObject(id));
            ASSERT_NE(readObjectOrCell<GObject>(lua, -1), nullptr);
            EXPECT_EQ(readObjectOrCell<LObject>(lua, -1), nullptr);
            constexpr std::string_view fixture{
                "\x00\xC0"
                "o"
                "\x78\x56\x34\x12\x02\x00\x00\x00",
                11
            };
            EXPECT_EQ(LuaUtil::serialize(lua, -1, global.get()), fixture);
            lua_pop(lua, 1);

            std::map<int, int> mapping{ { 2, 9 } };
            const auto local = createUserdataSerializer(true, &mapping);
            LuaUtil::pushDeserialized(lua, fixture, local.get());
            const auto* localObject = readObjectOrCell<LObject>(lua, -1);
            ASSERT_NE(localObject, nullptr);
            EXPECT_EQ(localObject->id(), (ObjectId{ 0x12345678, 9 }));
            EXPECT_EQ(readObjectOrCell<GObject>(lua, -1), nullptr);
            pushCachedObject(lua, LObject(ObjectId{ 0x12345678, 9 }));
            EXPECT_TRUE(lua_rawequal(lua, -1, -2));
            lua_pop(lua, 2);
        }

        TEST(MWLuaObjectCacheTest, selfUserdataBecomesInvalidWhenItsScriptIsRemoved)
        {
            LuaUtil::LuaState state{ nullptr, nullptr };
            lua_State* lua = state.unsafeState();
            SelfObject self{ LObject(ObjectId{ 42, 0 }) };
            auto handle = std::make_shared<SelfObject*>(&self);
            luaL_newmetatable(lua, selfObjectType);
            lua_pop(lua, 1);
            LuaUtil::Binding::pushUserdata(lua, selfObjectType, handle);

            EXPECT_EQ(readObjectOrCell<SelfObject>(lua, -1), &self);
            EXPECT_EQ(readObjectOrCell<LObject>(lua, -1), &self);
            EXPECT_EQ(readObjectOrCell<GObject>(lua, -1), nullptr);
            *handle = nullptr;
            EXPECT_EQ(readGameObject(lua, -1), nullptr);
            EXPECT_THROW(checkObjectOrCell<SelfObject>(lua, -1), std::runtime_error);
            lua_pop(lua, 1);
        }
    }
}
