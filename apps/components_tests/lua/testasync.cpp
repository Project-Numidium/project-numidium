#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <components/lua/callback.hpp>
#include <components/lua/luastate.hpp>
#include <components/testing/expecterror.hpp>
#include <components/testing/luatestutil.hpp>

namespace
{
    using namespace testing;

    struct LuaCoroutineCallbackTest : Test
    {
        void SetUp() override
        {
            mLua.protectedStackCall([&](lua_State* lua) {
                LuaUtil::pushAsyncInitializer(lua, [] { return 0.; }, [] { return 0.; });
                lua_newtable(lua);
                LuaUtil::setScriptId(lua, -1, LuaUtil::ScriptId{});
                LuaUtil::Binding::call(lua, 1, 1);
                lua_setglobal(lua, "async");
                lua_pushlightuserdata(lua, &mCb);
                LuaUtil::Binding::pushFunction<+[](lua_State* state) -> int {
                    auto& callback = *static_cast<LuaUtil::Callback*>(lua_touserdata(state, lua_upvalueindex(1)));
                    callback = LuaUtil::Callback::fromLua(state, 1);
                    return 0;
                }>(lua, 1);
                lua_setglobal(lua, "pass");
            });
        }

        LuaUtil::LuaState mLua{ nullptr, nullptr };
        LuaUtil::Callback mCb;
    };

    TEST_F(LuaCoroutineCallbackTest, CoroutineCallbacks)
    {
        internal::CaptureStdout();
        mLua.protectedStackCall([&](lua_State* lua) {
            TestingNumidium::runLua(lua, R"X(
                local s = 'test'
                coroutine.wrap(function()
                    pass(async:callback(function(v) print(s) end))
                end)()
            )X");
            lua_gc(lua, LUA_GCCOLLECT, 0);
            mCb.invoke(lua, 0);
            lua_pop(lua, 1);
        });
        EXPECT_THAT(internal::GetCapturedStdout(), "test\n");
    }

    TEST_F(LuaCoroutineCallbackTest, ErrorInCoroutineCallbacks)
    {
        mLua.protectedStackCall([&](lua_State* lua) {
            TestingNumidium::runLua(lua, R"X(
                coroutine.wrap(function()
                    pass(async:callback(function() error('COROUTINE CALLBACK') end))
                end)()
            )X");
            lua_gc(lua, LUA_GCCOLLECT, 0);
        });
        EXPECT_ERROR(mCb.invoke(mLua.unsafeState(), 0), "COROUTINE CALLBACK");
    }
}
