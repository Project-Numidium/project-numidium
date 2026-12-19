#include <gtest/gtest.h>

#include <components/lua/luastate.hpp>
#include <components/lua_ui/content.hpp>
#include <components/lua_ui/registerscriptsettings.hpp>
#include <components/lua_ui/scriptsettings.hpp>
#include <components/testing/luatestutil.hpp>

namespace
{
    using namespace testing;

    struct LuaUiContentTest : Test
    {
        LuaUtil::LuaState mLuaState{ nullptr, nullptr };
        LuaUtil::Binding::RegistryRef mNew;
        LuaUiContentTest()
        {
            mLuaState.addInternalLibSearchPath(
                std::filesystem::path{ NUMIDIUM_PROJECT_SOURCE_DIR } / "components" / "lua_ui");
            LuaUi::pushContentConstructor(mLuaState);
            auto* lua = mLuaState.unsafeState();
            mNew = LuaUtil::Binding::RegistryRef(lua, -1);
            lua_pop(lua, 1);
        }

        LuaUi::ContentView makeContent(std::string_view source)
        {
            auto* lua = mLuaState.unsafeState();
            LuaUtil::Binding::StackGuard stack(lua);
            mNew.push(lua);
            TestingNumidium::runLua(lua, source, 1);
            LuaUtil::Binding::call(lua, 1, 1);
            return LuaUi::ContentView(lua, -1);
        }

        void installConstructor(lua_State* lua)
        {
            mNew.push(lua);
            lua_setglobal(lua, "makeContent");
        }
    };

    TEST_F(LuaUiContentTest, ProtectedMetatable)
    {
        auto* lua = mLuaState.unsafeState();
        installConstructor(lua);
        std::string testScript = R"(
            assert(not pcall(function() setmetatable(makeContent{}, {}) end), 'Metatable is not protected')
            assert(getmetatable(makeContent{}) == false, 'Metatable is not protected')
        )";
        EXPECT_NO_THROW(TestingNumidium::runLua(lua, testScript));
    }

    TEST_F(LuaUiContentTest, Insert)
    {
        mLuaState.protectedStackCall([&](lua_State* lua) {
            installConstructor(lua);
            EXPECT_NO_THROW(TestingNumidium::runLua(lua, R"(
                local content = makeContent({ { name = 'a' }, { name = 'b' }, { name = 'c' } })
                content:insert(2, { name = 'inserted' })
                assert(#content == 4, 'Not inserted')
                assert(content:indexOf('a') == 1, 'Wrong index for a')
                assert(content:indexOf('inserted') == 2, 'Wrong index for inserted')
                assert(content:indexOf('b') == 3, 'Wrong index for b')
                assert(content:indexOf('c') == 4, 'Wrong index for c')
                )"));
        });
    }

    TEST_F(LuaUiContentTest, MakeHole)
    {
        mLuaState.protectedStackCall([&](lua_State* lua) {
            installConstructor(lua);
            EXPECT_NO_THROW(TestingNumidium::runLua(lua, R"(
                local content = makeContent({ {}, {} })
                local ok, value = pcall(function() return content[4] end)
                assert(ok, 'Out-of-bounds index raised an error')
                assert(value == nil, 'Out-of-bounds index did not return nil')
                )"));
        });
    }

    TEST_F(LuaUiContentTest, Create)
    {
        LuaUi::ContentView content = makeContent("return {{}, {}, {}}");
        EXPECT_EQ(content.size(mLuaState.unsafeState()), 3);
    }

    TEST_F(LuaUiContentTest, WrongType)
    {
        EXPECT_ANY_THROW(makeContent("return {{}, 'a', {}}"));
    }

    TEST_F(LuaUiContentTest, NameAccess)
    {
        mLuaState.protectedStackCall([&](lua_State* lua) {
            installConstructor(lua);
            EXPECT_NO_THROW(TestingNumidium::runLua(lua, R"(
                local content = makeContent({ {}, { name = 'a' } })
                assert(content:indexOf('a') ~= nil, 'Could not find named table')
                content['a'] = nil
                assert(#content == 1, 'Failed to remove')
                content:add({ name = 'b' })
                content['b'] = {}
                assert(#content == 2, 'Failed to insert')
                content:add({ name = 'c' })
                content:add({ name = 'c' })
                content['c'] = nil
                assert(content:indexOf('c') == nil, 'Failed to remove value inserted twice'..#content)
                )"));
        });
    }

    TEST_F(LuaUiContentTest, IndexOf)
    {
        mLuaState.protectedStackCall([&](lua_State* lua) {
            installConstructor(lua);
            EXPECT_NO_THROW(TestingNumidium::runLua(lua, R"(
                local content = makeContent({ {}, {}, {} })
                local child = {}
                content[3] = child
                assert(content:indexOf(child) == 3, 'Failed to assign')
                assert(content:indexOf({}) == nil, 'Found non-existent child')
                )"));
        });
    }

    TEST_F(LuaUiContentTest, BoundsChecks)
    {
        lua_State* lua = mLuaState.unsafeState();
        {
            LuaUi::ContentView content = makeContent("return {}");
            EXPECT_ANY_THROW(content.pushAt(lua, 0));
            EXPECT_EQ(content.size(lua), 0);
        }
        {
            LuaUi::ContentView content = makeContent("return {{}}");
            EXPECT_EQ(content.size(lua), 1);
            EXPECT_ANY_THROW(content.pushAt(lua, 1));
            content.pushAt(lua, 0);
            EXPECT_TRUE(lua_istable(lua, -1));
            lua_pop(lua, 1);
        }
    }

    TEST_F(LuaUiContentTest, SettingsPageUsesLiveOptions)
    {
        lua_State* lua = mLuaState.unsafeState();
        LuaUtil::Binding::pushFunction<LuaUi::registerSettingsPage>(lua);
        lua_setglobal(lua, "registerPage");
        LuaUtil::Binding::pushFunction<LuaUi::removeSettingsPage>(lua);
        lua_setglobal(lua, "removePage");
        struct ClearSettings
        {
            ~ClearSettings() { LuaUi::clearSettings(); }
        } clear;

        TestingNumidium::runLua(lua, R"(
            local metatable = { __eq = function() return true end }
            options = setmetatable({ name = 'old', searchHints = 'first' }, metatable)
            registerPage(options)
            registerPage(options)
            registerPage(setmetatable({ name = 'new', searchHints = 'first' }, metatable))
            options.name = 'new'
            options.searchHints = 'updated'
        )");
        ASSERT_EQ(LuaUi::scriptSettingsPageCount(), 3);
        const auto page = LuaUi::scriptSettingsPageAt(0);
        EXPECT_EQ(page.mName, "new");
        EXPECT_EQ(page.mSearchHints, "updated");
        EXPECT_FALSE(page.mElement);
        TestingNumidium::runLua(lua, "removePage(options)");
        ASSERT_EQ(LuaUi::scriptSettingsPageCount(), 1);
        EXPECT_EQ(LuaUi::scriptSettingsPageAt(0).mSearchHints, "first");
    }
}
