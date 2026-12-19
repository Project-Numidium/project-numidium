#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <components/lua/inputactions.hpp>
#include <components/lua/luastate.hpp>
#include <components/testing/util.hpp>

namespace
{
    using namespace testing;
    using namespace TestingNumidium;

    TEST(LuaInputActionsTest, MultiTree)
    {
        {
            LuaUtil::InputAction::MultiTree tree;
            auto a = tree.insert();
            auto b = tree.insert();
            auto c = tree.insert();
            auto d = tree.insert();
            EXPECT_TRUE(tree.multiEdge(c, { a, b }));
            EXPECT_TRUE(tree.multiEdge(a, { d }));
            EXPECT_FALSE(tree.multiEdge(d, { c }));
        }

        {
            LuaUtil::InputAction::MultiTree tree;
            auto a = tree.insert();
            auto b = tree.insert();
            auto c = tree.insert();
            EXPECT_TRUE(tree.multiEdge(b, { a }));
            EXPECT_TRUE(tree.multiEdge(c, { a, b }));
        }
    }

    TEST(LuaInputActionsTest, Registry)
    {
        using namespace LuaUtil;
        using namespace LuaUtil::InputAction;
        LuaState vm(nullptr, nullptr);
        lua_State* lua = vm.unsafeState();
        Registry registry;

        lua_pushboolean(lua, false);
        auto initial = captureValue(lua, -1);
        lua_pop(lua, 1);
        registry.insert(Info{ "a", Type::Boolean, "test", "a_name", "a_description", initial, false });
        registry.insert(Info{ "b", Type::Boolean, "test", "b_name", "b_description", initial, false });

        lua_newtable(lua);
        setScriptId(lua, -1, ScriptId{});
        const int hiddenData = lua_gettop(lua);
        const auto capture = [lua, hiddenData](const char* code) {
            Binding::loadText(lua, code, "input action");
            Binding::call(lua, 0, 1);
            auto out = Callback::capture(lua, -1, hiddenData);
            lua_pop(lua, 1);
            return out;
        };
        EXPECT_TRUE(registry.bind("a", capture("return function() return true end"), {}));
        EXPECT_TRUE(registry.bind("b", capture("return function(_, _, a) return a end"), { "a" }));
        EXPECT_FALSE(registry.bind("a", capture("return function() return false end"), { "b" }));
        registry.update(1.0);
        for (auto key : { "a", "b" })
        {
            pushValue(lua, registry.valueOfType(key, Type::Boolean));
            EXPECT_TRUE(lua_isboolean(lua, -1));
            EXPECT_TRUE(lua_toboolean(lua, -1));
            lua_pop(lua, 1);
        }
        EXPECT_THROW(registry.valueOfType("a", Type::Number), std::logic_error);
        lua_pop(lua, 1);
        EXPECT_EQ(lua_gettop(lua), 0);
    }
}
