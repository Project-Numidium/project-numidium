#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <components/lua/luastate.hpp>
#include <components/lua/readonly.hpp>
#include <components/testing/expecterror.hpp>
#include <components/testing/util.hpp>

namespace
{
    using namespace testing;

    constexpr VFS::Path::NormalizedView counterPath("aaa/counter.lua");

    TestingNumidium::VFSTestFile counterFile(R"X(
x = 42
return {
    get = function() return x end,
    inc = function(v) x = x + v end
}
)X");

    constexpr VFS::Path::NormalizedView invalidPath("invalid.lua");

    TestingNumidium::VFSTestFile invalidScriptFile("Invalid script");

    constexpr VFS::Path::NormalizedView testsPath("bbb/tests.lua");

    TestingNumidium::VFSTestFile testsFile(R"X(
return {
    -- should work
    sin = function(x) return math.sin(x) end,
    requireMathSin = function(x) return require('math').sin(x) end,
    useCounter = function()
        local counter = require('aaa.counter')
        counter.inc(1)
        return counter.get()
    end,
    callRawset = function()
        t = {a = 1, b = 2}
        rawset(t, 'b', 3)
        return t.b
    end,
    print = print,

    utf8Package = function()
        local text = utf8.char(65, 0x20ac, 0x1f600)
        assert(utf8.len(text, nil, nil) == 3)
        local a, b, c = utf8.codepoint(text, 1, -1)
        assert(a == 65 and b == 0x20ac and c == 0x1f600)
        assert(select('#', utf8.codepoint(text, 2, 1)) == 0)
        local pos, value = utf8.codes(text)()
        assert(pos == 1 and value == 65)
        local nextCode = utf8.codes(text)
        assert(nextCode() == 1 and nextCode() == 2 and nextCode() == 5 and nextCode() == nil)
        assert(utf8.offset(text, -1) == 5 and utf8.offset(text, 0, 3) == 2)
        assert(utf8.offset(text, 1e12) == nil)
        local invalid = string.char(65, 255)
        local count, failedAt = utf8.len(invalid)
        assert(count == nil and failedAt == 2)
        assert(not pcall(utf8.char, 1.5) and not pcall(utf8.offset, invalid, 1))
    end,

    iteratePlain = function()
        local sum = 0
        for k, v in pairs({a = 1, b = 2, c = 3}) do sum = sum + v end
        for i, v in ipairs({10, 20, 30}) do sum = sum + v end
        return sum
    end,
    honoursCustomPairs = function()
        local t = setmetatable({}, { __pairs = function(v) return next, {z = 9}, nil end })
        local sum = 0
        for k, v in pairs(t) do sum = sum + v end
        return sum
    end,
    iterateHiddenMetatable = function()
        local t = setmetatable({a = 1, b = 2}, { __metatable = false })
        local sum = 0
        for k, v in pairs(t) do sum = sum + v end
        for i, v in ipairs(setmetatable({7, 8}, { __metatable = false })) do sum = sum + v end
        return sum
    end,
    iterateReadOnly = function(t)
        local keys, sum = {}, 0
        for k, v in pairs(t) do keys[#keys + 1] = k; sum = sum + v end
        table.sort(keys)
        return table.concat(keys, ','), sum, #t
    end,
    iterateReadOnlyArray = function(t)
        local sum = 0
        for i, v in ipairs(t) do sum = sum + v end
        return sum, #t
    end,
    readOnlyIterationStateIsGuarded = function(t)
        local _, state = pairs(t)
        return rawequal(state, t)
    end,

    -- should throw an error
    incorrectRequire = function() require('counter') end,
    modifySystemLib = function() math.sin = 5 end,
    modifySystemLib2 = function() math.__index.sin = 5 end,
    rawsetSystemLib = function() rawset(math, 'sin', 5) end,
    callLoadstring = function() loadstring('print(1)') end,
    setSqr = function() require('sqrlib').sqr = math.sin end,
    setNumidiumName = function() require('numidium').name = 'abc' end,

    -- should work if API is registered
    sqr = function(x) return require('sqrlib').sqr(x) end,
    apiName = function() return require('test.api').name end
}
)X");

    constexpr VFS::Path::NormalizedView metaIndexErrorPath("metaindexerror.lua");

    TestingNumidium::VFSTestFile metaIndexErrorFile(
        "return setmetatable({}, { __index = function(t, key) error('meta index error') end })");

    std::string genBigScript()
    {
        std::stringstream buf;
        buf << "return function()\n";
        buf << "  x = {}\n";
        for (int i = 0; i < 1000; ++i)
            buf << "  x[" << i * 2 << "] = " << i << "\n";
        buf << "  return x\n";
        buf << "end\n";
        return buf.str();
    }

    constexpr VFS::Path::NormalizedView bigPath("big.lua");

    TestingNumidium::VFSTestFile bigScriptFile(genBigScript());

    constexpr VFS::Path::NormalizedView requireBigPath("requirebig.lua");

    TestingNumidium::VFSTestFile requireBigScriptFile("local x = require('big') ; return {x}");

    struct LuaStateTest : Test
    {
        std::unique_ptr<VFS::Manager> mVFS = TestingNumidium::createTestVFS({
            { counterPath, &counterFile },
            { testsPath, &testsFile },
            { invalidPath, &invalidScriptFile },
            { bigPath, &bigScriptFile },
            { requireBigPath, &requireBigScriptFile },
            { metaIndexErrorPath, &metaIndexErrorFile },
        });

        LuaUtil::ScriptsConfiguration mCfg;
        LuaUtil::LuaState mLua{ mVFS.get(), &mCfg };
    };

    using LuaUtil::Binding::RegistryRef;
    using LuaUtil::Binding::StackGuard;

    RegistryRef runScript(LuaUtil::LuaState& vm, const VFS::Path::Normalized& path,
        const std::string& envName = "unnamed", const std::map<std::string, RegistryRef>& packages = {})
    {
        RegistryRef result;
        vm.protectedStackCall([&](lua_State* lua) {
            vm.pushSandboxResult(path, envName, packages);
            result = RegistryRef(lua, -1);
        });
        return result;
    }

    void pushFunction(lua_State* lua, const RegistryRef& script, const char* name)
    {
        script.push(lua);
        lua_getfield(lua, -1, name);
        lua_remove(lua, -2);
    }

    template <class T = void, class... Args>
    T call(const RegistryRef& script, const char* name, Args... args)
    {
        lua_State* lua = script.state();
        StackGuard stack(lua);
        pushFunction(lua, script, name);
        (lua_pushnumber(lua, args), ...);
        if constexpr (std::is_void_v<T>)
            LuaUtil::Binding::call(lua, static_cast<int>(sizeof...(Args)), 0);
        else
        {
            LuaUtil::Binding::call(lua, static_cast<int>(sizeof...(Args)), 1);
            if constexpr (std::is_same_v<T, std::string>)
                return std::string(LuaUtil::Binding::checkString(lua, -1));
            else
                return static_cast<T>(LuaUtil::Binding::checkNumber(lua, -1));
        }
    }

    TEST_F(LuaStateTest, Sandbox)
    {
        const VFS::Path::Normalized path(counterPath);
        auto script1 = runScript(mLua, path);

        EXPECT_EQ(call<int>(script1, "get"), 42);
        call(script1, "inc", 3);
        EXPECT_EQ(call<int>(script1, "get"), 45);

        auto script2 = runScript(mLua, path);
        EXPECT_EQ(call<int>(script2, "get"), 42);
        call(script2, "inc", 1);
        EXPECT_EQ(call<int>(script2, "get"), 43);

        EXPECT_EQ(call<int>(script1, "get"), 45);
    }

    TEST_F(LuaStateTest, ArgumentConversion)
    {
        lua_State* lua = mLua.unsafeState();
        StackGuard stack(lua);
        using namespace LuaUtil::Binding;
        lua_pushnumber(lua, 3.14);
        EXPECT_DOUBLE_EQ(checkNumber(lua, -1), 3.14);
        EXPECT_ERROR(checkInteger(lua, -1), "integer expected");
        lua_pushliteral(lua, "3.14");
        EXPECT_EQ(checkString(lua, -1), "3.14");
        EXPECT_ERROR(checkNumber(lua, -1), "number expected");
        lua_pushnil(lua);
        EXPECT_ERROR(checkString(lua, -1), "string expected");
    }

    TEST_F(LuaStateTest, ErrorHandling)
    {
        const VFS::Path::Normalized path("invalid.lua");
        EXPECT_ERROR(runScript(mLua, path), "[string \"invalid.lua\"]:1:");
    }

    TEST_F(LuaStateTest, CustomRequire)
    {
        const VFS::Path::Normalized path("bbb/tests.lua");
        auto script = runScript(mLua, path);

        EXPECT_FLOAT_EQ(call<float>(script, "sin", 1), -call<float>(script, "requireMathSin", -1));

        EXPECT_EQ(call<int>(script, "useCounter"), 43);
        EXPECT_EQ(call<int>(script, "useCounter"), 44);
        {
            auto script2 = runScript(mLua, path);
            EXPECT_EQ(call<int>(script2, "useCounter"), 43);
        }
        EXPECT_EQ(call<int>(script, "useCounter"), 45);

        EXPECT_ERROR(call(script, "incorrectRequire"), "module not found: counter");
    }

    TEST_F(LuaStateTest, ReadOnly)
    {
        const VFS::Path::Normalized path("bbb/tests.lua");
        auto script = runScript(mLua, path);

        // rawset itself is allowed
        EXPECT_EQ(call<int>(script, "callRawset"), 3);

        // but read-only object can not be modified even with rawset
        EXPECT_ERROR(call(script, "rawsetSystemLib"), "'rawset' (table expected");
        EXPECT_ERROR(call(script, "modifySystemLib"), "attempt to index");
        EXPECT_ERROR(call(script, "modifySystemLib2"), "nil");

        lua_State* lua = mLua.unsafeState();
        StackGuard stack(lua);
        script.push(lua);
        lua_pushvalue(lua, -1);
        LuaUtil::wrapReadOnly(lua);
        ASSERT_TRUE(lua_getmetatable(lua, -1));
        lua_getfield(lua, -1, "t");
        EXPECT_TRUE(lua_rawequal(lua, -1, -4));
    }

    TEST_F(LuaStateTest, Utf8Package)
    {
        const auto script = runScript(mLua, VFS::Path::Normalized(testsPath));
        EXPECT_NO_THROW(call(script, "utf8Package"));
    }

    TEST_F(LuaStateTest, CoroutineRegistryReference)
    {
        lua_State* lua = mLua.unsafeState();
        lua_State* thread = lua_newthread(lua);
        lua_newtable(thread);
        lua_pushliteral(thread, "retained");
        lua_setfield(thread, -2, "value");
        LuaUtil::Binding::RegistryRef ref(thread, -1);
        EXPECT_EQ(lua_gettop(thread), 1);
        lua_pop(lua, 1);
        lua_gc(lua, LUA_GCCOLLECT, 0);

        LuaUtil::Binding::RegistryRef moved = std::move(ref);
        EXPECT_FALSE(ref);
        moved.push(lua);
        lua_getfield(lua, -1, "value");
        EXPECT_STREQ(lua_tostring(lua, -1), "retained");
        lua_pop(lua, 2);

        LuaUtil::LuaState other(nullptr, nullptr);
        EXPECT_THROW(moved.push(other.unsafeState()), std::logic_error);
        EXPECT_EQ(lua_gettop(lua), 0);
    }

    TEST_F(LuaStateTest, ProtectedHostCallRestoresStack)
    {
        lua_State* lua = mLua.unsafeState();
        lua_pushinteger(lua, 7);
        auto fail = [](lua_State*) { throw std::runtime_error("host error"); };
        for (int i = 0; i < 3; ++i)
        {
            EXPECT_ERROR(mLua.protectedStackCall(fail), "host error");
            EXPECT_EQ(lua_gettop(lua), 1);
        }
        EXPECT_NO_THROW(mLua.protectedStackCall([](lua_State*) {}));
        EXPECT_EQ(lua_tointeger(lua, -1), 7);
        lua_pop(lua, 1);
    }

    TEST_F(LuaStateTest, Iteration)
    {
        const VFS::Path::Normalized path("bbb/tests.lua");
        auto script = runScript(mLua, path);

        EXPECT_EQ(call<int>(script, "iteratePlain"), 66);
        EXPECT_EQ(call<int>(script, "honoursCustomPairs"), 9);
        EXPECT_EQ(call<int>(script, "iterateHiddenMetatable"), 18);

        mLua.protectedStackCall([&](lua_State* lua) {
            lua_newtable(lua);
            lua_pushinteger(lua, 1);
            lua_setfield(lua, -2, "a");
            lua_pushinteger(lua, 2);
            lua_setfield(lua, -2, "b");
            lua_pushinteger(lua, 3);
            lua_setfield(lua, -2, "c");
            LuaUtil::wrapReadOnly(lua);
            const int hash = lua_gettop(lua);

            pushFunction(lua, script, "iterateReadOnly");
            lua_pushvalue(lua, hash);
            LuaUtil::Binding::call(lua, 1, 3);
            EXPECT_EQ(LuaUtil::Binding::checkString(lua, -3), "a,b,c");
            EXPECT_EQ(lua_tointeger(lua, -2), 6);
            EXPECT_EQ(lua_tointeger(lua, -1), 0);
            lua_pop(lua, 3);

            pushFunction(lua, script, "iterateReadOnlyArray");
            lua_newtable(lua);
            for (int i = 1; i <= 3; ++i)
            {
                lua_pushinteger(lua, i * 10);
                lua_rawseti(lua, -2, i);
            }
            LuaUtil::wrapReadOnly(lua);
            LuaUtil::Binding::call(lua, 1, 2);
            EXPECT_EQ(lua_tointeger(lua, -2), 60);
            EXPECT_EQ(lua_tointeger(lua, -1), 3);
            lua_pop(lua, 2);

            pushFunction(lua, script, "readOnlyIterationStateIsGuarded");
            lua_pushvalue(lua, hash);
            LuaUtil::Binding::call(lua, 1, 1);
            EXPECT_TRUE(lua_toboolean(lua, -1));
        });
    }

    TEST_F(LuaStateTest, Print)
    {
        const VFS::Path::Normalized path("bbb/tests.lua");
        {
            auto script = runScript(mLua, path);
            testing::internal::CaptureStdout();
            call(script, "print", 1, 2, 3);
            std::string output = testing::internal::GetCapturedStdout();
            EXPECT_EQ(output, "unnamed:\t1\t2\t3\n");
        }
        {
            auto script = runScript(mLua, path, "prefix");
            testing::internal::CaptureStdout();
            call(script, "print"); // print with no arguments
            std::string output = testing::internal::GetCapturedStdout();
            EXPECT_EQ(output, "prefix:\n");
        }
    }

    TEST_F(LuaStateTest, UnsafeFunction)
    {
        const VFS::Path::Normalized path("bbb/tests.lua");
        auto script = runScript(mLua, path);
        EXPECT_ERROR(call(script, "callLoadstring"), "a nil value");
    }

    TEST_F(LuaStateTest, ProvideAPI)
    {
        LuaUtil::LuaState lua(mVFS.get(), &mCfg);
        lua.protectedStackCall([&](lua_State* state) {
            const auto makeApi = [state](const char* name) {
                StackGuard stack(state);
                lua_newtable(state);
                lua_pushstring(state, name);
                lua_setfield(state, -2, "name");
                LuaUtil::wrapReadOnly(state);
                std::map<std::string, RegistryRef> api;
                api.emplace("test.api", RegistryRef(state, -1));
                return api;
            };
            const VFS::Path::Normalized path("bbb/tests.lua");
            const auto script1 = runScript(lua, path, "", makeApi("api1"));

            lua_newtable(state);
            LuaUtil::Binding::setFunction<+[](lua_State* l) -> int {
                const auto x = LuaUtil::Binding::checkInteger(l, 1);
                lua_pushinteger(l, x * x);
                return 1;
            }>(state, "sqr");
            lua.addCommonPackage("sqrlib", state, -1);
            const auto script2 = runScript(lua, path, "", makeApi("api2"));

            EXPECT_ERROR(call(script1, "sqr", 3), "module not found: sqrlib");
            EXPECT_EQ(call<int>(script2, "sqr", 3), 9);
            EXPECT_EQ(call<std::string>(script1, "apiName"), "api1");
            EXPECT_EQ(call<std::string>(script2, "apiName"), "api2");
        });
    }

    TEST_F(LuaStateTest, GetLuaVersion)
    {
        EXPECT_THAT(LuaUtil::getLuaVersion(), HasSubstr("Lua"));
    }

    TEST_F(LuaStateTest, RemovedScriptsGarbageCollecting)
    {
        auto getMem = [&] {
            for (int i = 0; i < 5; ++i)
                lua_gc(mLua.unsafeState(), LUA_GCCOLLECT, 0);
            return mLua.getTotalMemoryUsage();
        };
        int64_t memWithScript;
        const VFS::Path::Normalized path("requireBig.lua");
        {
            auto s = runScript(mLua, path);
            memWithScript = getMem();
        }
        for (int i = 0; i < 100; ++i) // run many times to make small memory leaks visible
            runScript(mLua, path);
        int64_t memWithoutScript = getMem();
        // At this moment all instances of the script should be garbage-collected.
        EXPECT_LT(memWithoutScript, memWithScript);
    }

    TEST_F(LuaStateTest, SafeIndexMetamethod)
    {
        const VFS::Path::Normalized path("metaIndexError.lua");
        const auto table = runScript(mLua, path);
        EXPECT_ERROR(mLua.protectedStackCall([&](lua_State* lua) {
            table.push(lua);
            lua_getfield(lua, -1, "any key");
        }),
            "meta index error");
    }
}
