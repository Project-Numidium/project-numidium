#include <filesystem>
#include <fstream>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <components/lua/callback.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/serialization.hpp>
#include <components/lua/storage.hpp>
#include <components/testing/luatestutil.hpp>

namespace
{
    using namespace testing;

    void setSection(
        lua_State* lua, LuaUtil::LuaStorage& storage, const char* global, const char* section, bool readOnly = false)
    {
        storage.pushSection(lua, section, readOnly);
        lua_setglobal(lua, global);
    }

    TEST(LuaUtilStorageTest, Subscribe)
    {
        // Note: LuaUtil::Callback can be used only if Lua is initialized via LuaUtil::LuaState
        LuaUtil::LuaState luaState{ nullptr, nullptr };
        luaState.protectedStackCall([](lua_State* lua) {
            LuaUtil::LuaStorage storage;
            storage.setActive(true);

            LuaUtil::pushAsyncInitializer(lua, [] { return 0.0; }, [] { return 0.0; });
            lua_newtable(lua);
            LuaUtil::setScriptId(lua, -1, LuaUtil::ScriptId{});
            LuaUtil::Binding::call(lua, 1, 1);
            lua_setglobal(lua, "async");

            setSection(lua, storage, "mutable", "test");
            setSection(lua, storage, "ro", "test", true);

            TestingNumidium::runLua(lua, R"(
                callbackCalls = {}
                ro:subscribe(async:callback(function(section, key)
                    table.insert(callbackCalls, section .. '_' .. (key or '*'))
                end))
            )");

            TestingNumidium::runLua(lua, "mutable:set('x', 5)");
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "mutable:get('x')"), 5);
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "ro:get('x')"), 5);

            EXPECT_THROW(TestingNumidium::runLua(lua, "ro:set('y', 3)"), std::exception);

            TestingNumidium::runLua(lua, "t1 = mutable:asTable()");
            TestingNumidium::runLua(lua, "t2 = ro:asTable()");
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "t1.x"), 5);
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "t2.x"), 5);

            TestingNumidium::runLua(lua, "mutable:reset()");
            EXPECT_TRUE(TestingNumidium::evalLua<bool>(lua, "ro:get('x') == nil"));

            TestingNumidium::runLua(lua, "mutable:reset({x=4, y=7})");
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "ro:get('x')"), 4);
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "ro:get('y')"), 7);

            EXPECT_THAT(TestingNumidium::evalLua<std::string>(lua, "table.concat(callbackCalls, ', ')"),
                "test_x, test_*, test_*");
        });
    }

    TEST(LuaUtilStorageTest, Table)
    {
        LuaUtil::LuaState luaState{ nullptr, nullptr };
        luaState.protectedStackCall([](lua_State* lua) {
            LuaUtil::LuaStorage storage;
            storage.setActive(true);
            setSection(lua, storage, "mutable", "test");
            setSection(lua, storage, "ro", "test", true);

            TestingNumidium::runLua(lua, "mutable:set('x', { y = 'abc', z = 7 })");
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "mutable:get('x').z"), 7);
            EXPECT_THROW(TestingNumidium::runLua(lua, "mutable:get('x').z = 3"), std::exception);
            EXPECT_NO_THROW(TestingNumidium::runLua(lua, "mutable:getCopy('x').z = 3"));
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "mutable:get('x').z"), 7);
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "ro:get('x').z"), 7);
            EXPECT_EQ(TestingNumidium::evalLua<std::string>(lua, "ro:get('x').y"), "abc");
        });
    }

    TEST(LuaUtilStorageTest, Saving)
    {
        LuaUtil::LuaState luaState{ nullptr, nullptr };
        luaState.protectedStackCall([](lua_State* lua) {
            LuaUtil::LuaStorage storage;
            storage.setActive(true);

            setSection(lua, storage, "permanent", "permanent");
            setSection(lua, storage, "temporary", "temporary");
            TestingNumidium::runLua(lua, "temporary:removeOnExit()");
            TestingNumidium::runLua(lua, "permanent:set('x', 1)");
            TestingNumidium::runLua(lua, "temporary:set('y', 2)");

            const auto tmpFile = std::filesystem::temp_directory_path() / "test_storage.bin";
            storage.save(lua, tmpFile);
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "permanent:get('x')"), 1);
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "temporary:get('y')"), 2);

            storage.clearTemporaryAndRemoveCallbacks();
            setSection(lua, storage, "permanent", "permanent");
            setSection(lua, storage, "temporary", "temporary");
            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "permanent:get('x')"), 1);
            EXPECT_TRUE(TestingNumidium::evalLua<bool>(lua, "temporary:get('y') == nil"));

            TestingNumidium::runLua(lua, "permanent:set('x', 3)");
            TestingNumidium::runLua(lua, "permanent:set('z', 4)");

            LuaUtil::LuaStorage storage2;
            storage2.setActive(true);
            storage2.load(lua, tmpFile);
            setSection(lua, storage2, "permanent", "permanent");
            setSection(lua, storage2, "temporary", "temporary");

            EXPECT_EQ(TestingNumidium::evalLua<int>(lua, "permanent:get('x')"), 1);
            EXPECT_TRUE(TestingNumidium::evalLua<bool>(lua, "permanent:get('z') == nil"));
            EXPECT_TRUE(TestingNumidium::evalLua<bool>(lua, "temporary:get('y') == nil"));
        });
    }

    TEST(LuaUtilStorageTest, InvalidData)
    {
        LuaUtil::LuaState luaState{ nullptr, nullptr };
        luaState.protectedStackCall([](lua_State* lua) {
            LuaUtil::LuaStorage storage;
            storage.setActive(true);

            const auto tmpFile = std::filesystem::temp_directory_path() / "test_invalid_storage.bin";
            {
                std::ofstream fout(tmpFile, std::ios::binary);
                lua_pushnumber(lua, 1.0);
                const std::string serialized = LuaUtil::serialize(lua, -1);
                lua_pop(lua, 1);
                fout.write(serialized.data(), serialized.size());
            }

            EXPECT_NO_THROW(storage.load(lua, tmpFile));
            storage.pushAllSections(lua);
            lua_pushnil(lua);
            EXPECT_EQ(lua_next(lua, -2), 0);
            std::filesystem::remove(tmpFile);
        });
    }

}
