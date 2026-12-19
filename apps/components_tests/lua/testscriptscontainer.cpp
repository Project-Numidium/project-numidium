#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <components/esm/luascripts.hpp>

#include <components/lua/callback.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/scriptscontainer.hpp>
#include <components/lua/scripttracker.hpp>

#include <components/testing/luatestutil.hpp>
#include <components/testing/util.hpp>

namespace
{
    using namespace testing;
    using namespace TestingNumidium;
    using LuaUtil::Binding::RegistryRef;
    using LuaUtil::Binding::StackGuard;

    LuaUtil::BinaryData serializeTable(lua_State* lua, std::string_view source)
    {
        StackGuard stack(lua);
        runLua(lua, source, 1);
        return LuaUtil::serialize(lua, -1);
    }

    RegistryRef counterFunction(lua_State* lua, int& counter, bool useArgument = false)
    {
        StackGuard stack(lua);
        lua_pushlightuserdata(lua, &counter);
        lua_pushboolean(lua, useArgument);
        LuaUtil::Binding::pushFunction<+[](lua_State* state) -> int {
            auto& result = *static_cast<int*>(lua_touserdata(state, lua_upvalueindex(1)));
            result += lua_toboolean(state, lua_upvalueindex(2)) ? LuaUtil::Binding::checkInteger(state, 1) : 1;
            return 0;
        }>(lua, 2);
        return RegistryRef(lua, -1);
    }

    RegistryRef retain(const RegistryRef& fn)
    {
        auto* lua = fn.state();
        StackGuard stack(lua);
        fn.push(lua);
        return RegistryRef(lua, -1);
    }

    constexpr VFS::Path::NormalizedView invalidPath("invalid.lua");

    VFSTestFile invalidScript("not a script");

    constexpr VFS::Path::NormalizedView incorrectPath("incorrect.lua");

    VFSTestFile incorrectScript(
        "return { incorrectSection = {}, engineHandlers = { incorrectHandler = function() end } }");

    constexpr VFS::Path::NormalizedView emptyPath("empty.lua");

    VFSTestFile emptyScript("");

    constexpr VFS::Path::NormalizedView test1Path("test1.lua");
    constexpr VFS::Path::NormalizedView test2Path("test2.lua");

    VFSTestFile testScript(R"X(
return {
    engineHandlers = {
        onUpdate = function(dt) print(' update ' .. tostring(dt)) end,
        onLoad = function() print('load') end,
    },
    eventHandlers = {
        Event1 = function(eventData) print(' event1 ' .. tostring(eventData.x)) end,
        Event2 = function(eventData) print(' event2 ' .. tostring(eventData.x)) end,
        Print = function() print('print') end
    }
}
)X");

    constexpr VFS::Path::NormalizedView stopEventPath("stopevent.lua");

    constexpr VFS::Path::NormalizedView nativeTimerPath("nativetimer.lua");
    VFSTestFile nativeTimerScript(R"lua(
local async = require('numidium.async')
local count = 0
local named = async:registerTimerCallback('timer', function(arg) count = count + arg.amount end)
return { engineHandlers = {
    onInit = function()
        async:newSimulationTimer(2, named, { amount = 7 })
        async:newUnsavableSimulationTimer(1, function() count = count + 3 end)
    end,
    onSave = function() return count end,
    onLoad = function(saved) count = saved end,
} }
)lua");

    VFSTestFile stopEventScript(R"X(
return {
    eventHandlers = {
        Event1 = function(eventData)
            print(' event1 ' .. tostring(eventData.x))
            return eventData.x >= 1
        end
    }
}
)X");

    constexpr VFS::Path::NormalizedView loadSave1Path("loadsave1.lua");
    constexpr VFS::Path::NormalizedView loadSave2Path("loadsave2.lua");

    VFSTestFile loadSaveScript(R"X(
x = 0
y = 0
return {
    engineHandlers = {
        onSave = function(state)
            return {x = x, y = y}
        end,
        onLoad = function(state)
            x, y = state.x, state.y
        end
    },
    eventHandlers = {
        Set = function(eventData)
            eventData.n = eventData.n - 1
            if eventData.n == 0 then
                x, y = eventData.x, eventData.y
            end
        end,
        Print = function()
            print(x, y)
        end
    }
}
)X");

    constexpr VFS::Path::NormalizedView testInterfacePath("testinterface.lua");

    VFSTestFile interfaceScript(R"X(
return {
    interfaceName = "TestInterface",
    interface = {
        fn = function(x) print('FN', x) end,
        value = 3.5
    },
}
)X");

    constexpr VFS::Path::NormalizedView overrideInterfacePath("overrideinterface.lua");

    VFSTestFile overrideInterfaceScript(R"X(
local old = nil
local interface = {
    fn = function(x)
        print('NEW FN', x)
        old.fn(x)
    end,
    value,
}
return {
    interfaceName = "TestInterface",
    interface = interface,
    engineHandlers = {
        onInit = function() print('init') end,
        onLoad = function() print('load') end,
        onInterfaceOverride = function(oldInterface)
            print('override')
            old = oldInterface
            interface.value = oldInterface.value + 1
        end
    },
}
)X");

    constexpr VFS::Path::NormalizedView useInterfacePath("useinterface.lua");

    VFSTestFile useInterfaceScript(R"X(
local interfaces = require('numidium.interfaces')
return {
    engineHandlers = {
        onUpdate = function()
            interfaces.TestInterface.fn(interfaces.TestInterface.value)
        end,
    },
}
)X");

    constexpr VFS::Path::NormalizedView unloadPath("unload.lua");

    VFSTestFile unloadScript(R"X(
x = 0
y = 0
z = 0
return {
    engineHandlers = {
        onSave = function(state)
            print('saving', x, y, z)
            return {x = x, y = y}
        end,
        onLoad = function(state)
            x, y = state.x, state.y
            print('loaded', x, y, z)
        end
    },
    eventHandlers = {
        Set = function(eventData)
            x, y, z = eventData.x, eventData.y, eventData.z
        end
    }
}
)X");

    constexpr VFS::Path::NormalizedView customDataPath("customdata.lua");

    VFSTestFile customDataScript(R"X(
data = nil
return {
    engineHandlers = {
        onSave = function()
            return data
        end,
        onLoad = function(state)
            data = state
        end,
        onInit = function(state)
            data = state
        end
    },
    eventHandlers = {
        WakeUp = function()
        end
    }
}
)X");

    struct LuaScriptsContainerTest : Test
    {
        std::unique_ptr<VFS::Manager> mVFS = createTestVFS({
            { invalidPath, &invalidScript },
            { incorrectPath, &incorrectScript },
            { emptyPath, &emptyScript },
            { test1Path, &testScript },
            { test2Path, &testScript },
            { stopEventPath, &stopEventScript },
            { nativeTimerPath, &nativeTimerScript },
            { loadSave1Path, &loadSaveScript },
            { loadSave2Path, &loadSaveScript },
            { testInterfacePath, &interfaceScript },
            { overrideInterfacePath, &overrideInterfaceScript },
            { useInterfacePath, &useInterfaceScript },
            { unloadPath, &unloadScript },
            { customDataPath, &customDataScript },
        });

        LuaUtil::ScriptsConfiguration mCfg;
        LuaUtil::LuaState mLua{ mVFS.get(), &mCfg };

        LuaScriptsContainerTest()
        {
            ESM::LuaScriptsCfg cfg;
            LuaUtil::parseNumidiumScripts(cfg, R"X(
CUSTOM: invalid.lua
CUSTOM: incorrect.lua
CUSTOM: empty.lua
CUSTOM: test1.lua
CUSTOM: stopEvent.lua
CUSTOM: nativetimer.lua
CUSTOM: test2.lua
NPC: loadSave1.lua
CUSTOM, NPC: loadSave2.lua
CUSTOM, PLAYER: testInterface.lua
CUSTOM, PLAYER: overrideInterface.lua
CUSTOM, PLAYER: useInterface.lua
CUSTOM: unload.lua
CUSTOM: customdata.lua
)X");
            mCfg.init(std::move(cfg), false);
        }

        int getId(VFS::Path::NormalizedView path) const
        {
            const std::optional<int> id = mCfg.findId(path);
            if (!id.has_value())
                throw std::invalid_argument("Script id is not found: " + std::string(path.value()));
            return *id;
        }
    };

    TEST_F(LuaScriptsContainerTest, addCustomScriptShouldNotStartInvalidScript)
    {
        int packageLoads = 0;
        mLua.protectedStackCall([&](lua_State* lua) {
            auto loader = counterFunction(lua, packageLoads);
            loader.push(lua);
            mLua.addCommonPackage("test.initializer", lua, -1);
        });
        LuaUtil::ScriptsContainer scripts(&mLua, "Test");
        testing::internal::CaptureStdout();
        EXPECT_FALSE(scripts.addCustomScript(getId(invalidPath)));
        std::string output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, HasSubstr("Can't start Test[invalid.lua]"));
        EXPECT_EQ(packageLoads, 0);
    }

    TEST_F(LuaScriptsContainerTest, addCustomScriptShouldNotSuportScriptsWithInvalidHandlerAndSection)
    {
        LuaUtil::ScriptsContainer scripts(&mLua, "Test");
        testing::internal::CaptureStdout();
        EXPECT_TRUE(scripts.addCustomScript(getId(incorrectPath)));
        std::string output = testing::internal::GetCapturedStdout();
        EXPECT_THAT(output, HasSubstr("Not supported handler 'incorrectHandler' in Test[incorrect.lua]"));
        EXPECT_THAT(output, HasSubstr("Not supported section 'incorrectSection' in Test[incorrect.lua]"));
    }

    TEST_F(LuaScriptsContainerTest, addCustomScriptShouldReturnFalseForDuplicates)
    {
        LuaUtil::ScriptsContainer scripts(&mLua, "Test");
        EXPECT_TRUE(scripts.addCustomScript(getId(emptyPath)));
        EXPECT_FALSE(scripts.addCustomScript(getId(emptyPath)));
    }

    TEST_F(LuaScriptsContainerTest, CallHandler)
    {
        LuaUtil::ScriptsContainer scripts(&mLua, "Test");
        testing::internal::CaptureStdout();
        EXPECT_TRUE(scripts.addCustomScript(getId(test1Path)));
        EXPECT_TRUE(scripts.addCustomScript(getId(stopEventPath)));
        EXPECT_TRUE(scripts.addCustomScript(getId(test2Path)));
        scripts.update(1.5f);
        EXPECT_EQ(internal::GetCapturedStdout(),
            "Test[test1.lua]:\t update 1.5\n"
            "Test[test2.lua]:\t update 1.5\n");
    }

    TEST_F(LuaScriptsContainerTest, CallEvent)
    {
        LuaUtil::ScriptsContainer scripts(&mLua, "Test");

        EXPECT_TRUE(scripts.addCustomScript(getId(test1Path)));
        EXPECT_TRUE(scripts.addCustomScript(getId(stopEventPath)));
        EXPECT_TRUE(scripts.addCustomScript(getId(test2Path)));

        auto* lua = mLua.unsafeState();
        std::string x0 = serializeTable(lua, "return {x = 0.5}");
        std::string x1 = serializeTable(lua, "return {x = 1.5}");

        {
            testing::internal::CaptureStdout();
            scripts.receiveEvent("SomeEvent", x1);
            EXPECT_EQ(internal::GetCapturedStdout(), "");
        }
        {
            testing::internal::CaptureStdout();
            scripts.receiveEvent("Event1", x1);
            EXPECT_EQ(internal::GetCapturedStdout(),
                "Test[test2.lua]:\t event1 1.5\n"
                "Test[stopevent.lua]:\t event1 1.5\n"
                "Test[test1.lua]:\t event1 1.5\n");
        }
        {
            testing::internal::CaptureStdout();
            scripts.receiveEvent("Event2", x1);
            EXPECT_EQ(internal::GetCapturedStdout(),
                "Test[test2.lua]:\t event2 1.5\n"
                "Test[test1.lua]:\t event2 1.5\n");
        }
        {
            testing::internal::CaptureStdout();
            scripts.receiveEvent("Event1", x0);
            EXPECT_EQ(internal::GetCapturedStdout(),
                "Test[test2.lua]:\t event1 0.5\n"
                "Test[stopevent.lua]:\t event1 0.5\n");
        }
        {
            testing::internal::CaptureStdout();
            scripts.receiveEvent("Event2", x0);
            EXPECT_EQ(internal::GetCapturedStdout(),
                "Test[test2.lua]:\t event2 0.5\n"
                "Test[test1.lua]:\t event2 0.5\n");
        }
    }

    TEST_F(LuaScriptsContainerTest, RemoveScript)
    {
        LuaUtil::ScriptsContainer scripts(&mLua, "Test");

        EXPECT_TRUE(scripts.addCustomScript(getId(test1Path)));
        EXPECT_TRUE(scripts.addCustomScript(getId(stopEventPath)));
        EXPECT_TRUE(scripts.addCustomScript(getId(test2Path)));

        auto* lua = mLua.unsafeState();
        std::string x = serializeTable(lua, "return {x = 0.5}");

        {
            testing::internal::CaptureStdout();
            scripts.update(1.5f);
            scripts.receiveEvent("Event1", x);
            EXPECT_EQ(internal::GetCapturedStdout(),
                "Test[test1.lua]:\t update 1.5\n"
                "Test[test2.lua]:\t update 1.5\n"
                "Test[test2.lua]:\t event1 0.5\n"
                "Test[stopevent.lua]:\t event1 0.5\n");
        }
        {
            testing::internal::CaptureStdout();
            const int stopEventScriptId = getId(stopEventPath);
            EXPECT_TRUE(scripts.hasScript(stopEventScriptId));
            scripts.removeScript(stopEventScriptId);
            EXPECT_FALSE(scripts.hasScript(stopEventScriptId));
            scripts.update(1.5f);
            scripts.receiveEvent("Event1", x);
            EXPECT_EQ(internal::GetCapturedStdout(),
                "Test[test1.lua]:\t update 1.5\n"
                "Test[test2.lua]:\t update 1.5\n"
                "Test[test2.lua]:\t event1 0.5\n"
                "Test[test1.lua]:\t event1 0.5\n");
        }
        {
            testing::internal::CaptureStdout();
            scripts.removeScript(getId(test1Path));
            scripts.update(1.5f);
            scripts.receiveEvent("Event1", x);
            EXPECT_EQ(internal::GetCapturedStdout(),
                "Test[test2.lua]:\t update 1.5\n"
                "Test[test2.lua]:\t event1 0.5\n");
        }
    }

    TEST_F(LuaScriptsContainerTest, AutoStart)
    {
        LuaUtil::ScriptsContainer scripts(&mLua, "Test");
        scripts.setAutoStartConf(mCfg.getPlayerConf());
        testing::internal::CaptureStdout();
        scripts.addAutoStartedScripts();
        scripts.update(1.5f);
        EXPECT_EQ(internal::GetCapturedStdout(),
            "Test[overrideinterface.lua]:\toverride\n"
            "Test[overrideinterface.lua]:\tinit\n"
            "Test[overrideinterface.lua]:\tNEW FN\t4.5\n"
            "Test[testinterface.lua]:\tFN\t4.5\n");
    }

    TEST_F(LuaScriptsContainerTest, Interface)
    {
        LuaUtil::ScriptsContainer scripts(&mLua, "Test");
        scripts.setAutoStartConf(mCfg.getLocalConf(ESM::REC_CREA, ESM::RefId(), ESM::RefNum()));
        const int addIfaceId = getId(testInterfacePath);
        const int overrideIfaceId = getId(overrideInterfacePath);
        const int useIfaceId = getId(useInterfacePath);

        testing::internal::CaptureStdout();
        scripts.addAutoStartedScripts();
        scripts.update(1.5f);
        EXPECT_EQ(internal::GetCapturedStdout(), "");

        testing::internal::CaptureStdout();
        EXPECT_TRUE(scripts.addCustomScript(addIfaceId));
        EXPECT_TRUE(scripts.addCustomScript(overrideIfaceId));
        EXPECT_TRUE(scripts.addCustomScript(useIfaceId));
        scripts.update(1.5f);
        scripts.removeScript(overrideIfaceId);
        scripts.update(1.5f);
        EXPECT_EQ(internal::GetCapturedStdout(),
            "Test[overrideinterface.lua]:\toverride\n"
            "Test[overrideinterface.lua]:\tinit\n"
            "Test[overrideinterface.lua]:\tNEW FN\t4.5\n"
            "Test[testinterface.lua]:\tFN\t4.5\n"
            "Test[testinterface.lua]:\tFN\t3.5\n");
    }

    TEST_F(LuaScriptsContainerTest, LoadSave)
    {
        LuaUtil::ScriptsContainer scripts1(&mLua, "Test");
        LuaUtil::ScriptsContainer scripts2(&mLua, "Test");
        LuaUtil::ScriptsContainer scripts3(&mLua, "Test");
        scripts1.setAutoStartConf(mCfg.getLocalConf(ESM::REC_NPC_, ESM::RefId(), ESM::RefNum()));
        scripts2.setAutoStartConf(mCfg.getLocalConf(ESM::REC_NPC_, ESM::RefId(), ESM::RefNum()));
        scripts3.setAutoStartConf(mCfg.getPlayerConf());

        scripts1.addAutoStartedScripts();
        EXPECT_TRUE(scripts1.addCustomScript(getId(test1Path)));

        auto* lua = mLua.unsafeState();
        scripts1.receiveEvent("Set", serializeTable(lua, "return {n = 1, x = 0.5, y = 3.5}"));
        scripts1.receiveEvent("Set", serializeTable(lua, "return {n = 2, x = 2.5, y = 1.5}"));

        ESM::LuaScripts data;
        scripts1.save(data);

        {
            testing::internal::CaptureStdout();
            scripts2.load(data);
            scripts2.receiveEvent("Print", "");
            EXPECT_EQ(internal::GetCapturedStdout(),
                "Test[test1.lua]:\tload\n"
                "Test[loadsave2.lua]:\t0.5\t3.5\n"
                "Test[loadsave1.lua]:\t2.5\t1.5\n"
                "Test[test1.lua]:\tprint\n");
            EXPECT_FALSE(scripts2.hasScript(getId(testInterfacePath)));
        }
        {
            testing::internal::CaptureStdout();
            scripts3.load(data);
            scripts3.receiveEvent("Print", "");
            EXPECT_EQ(internal::GetCapturedStdout(),
                "Ignoring Test[loadsave1.lua]; this script is not allowed here\n"
                "Test[test1.lua]:\tload\n"
                "Test[overrideinterface.lua]:\toverride\n"
                "Test[overrideinterface.lua]:\tinit\n"
                "Test[loadsave2.lua]:\t0.5\t3.5\n"
                "Test[test1.lua]:\tprint\n");
            EXPECT_TRUE(scripts3.hasScript(getId(testInterfacePath)));
        }
    }

    TEST_F(LuaScriptsContainerTest, Timers)
    {
        using TimerType = LuaUtil::ScriptsContainer::TimerType;
        LuaUtil::ScriptsContainer scripts(&mLua, "Test");
        const int test1Id = getId(test1Path);
        const int test2Id = getId(test2Path);

        testing::internal::CaptureStdout();
        EXPECT_TRUE(scripts.addCustomScript(test1Id));
        EXPECT_TRUE(scripts.addCustomScript(test2Id));
        EXPECT_EQ(internal::GetCapturedStdout(), "");

        int counter1 = 0, counter2 = 0, counter3 = 0, counter4 = 0;
        const auto fn1 = counterFunction(mLua.unsafeState(), counter1);
        const auto fn2 = counterFunction(mLua.unsafeState(), counter2);
        const auto fn3 = counterFunction(mLua.unsafeState(), counter3, true);
        const auto fn4 = counterFunction(mLua.unsafeState(), counter4, true);

        scripts.registerTimerCallback(test1Id, "A", retain(fn3));
        scripts.registerTimerCallback(test1Id, "B", retain(fn4));
        scripts.registerTimerCallback(test2Id, "B", retain(fn3));
        scripts.registerTimerCallback(test2Id, "A", retain(fn4));

        scripts.processTimers(1, 2, 0.5);

        const auto addTimer = [&](TimerType type, double time, int id, std::string_view name, int arg) {
            auto* lua = mLua.unsafeState();
            StackGuard stack(lua);
            lua_pushinteger(lua, arg);
            scripts.setupSerializableTimer(type, time, id, name, lua, -1);
        };

        addTimer(TimerType::SIMULATION_TIME, 10, test1Id, "B", 3);
        addTimer(TimerType::GAME_TIME, 10, test2Id, "B", 4);
        addTimer(TimerType::SIMULATION_TIME, 5, test1Id, "A", 1);
        addTimer(TimerType::GAME_TIME, 5, test2Id, "A", 2);
        addTimer(TimerType::SIMULATION_TIME, 15, test1Id, "A", 10);
        addTimer(TimerType::SIMULATION_TIME, 15, test1Id, "B", 20);

        scripts.setupUnsavableTimer(TimerType::SIMULATION_TIME, 10, test2Id, retain(fn2));
        scripts.setupUnsavableTimer(TimerType::GAME_TIME, 10, test1Id, retain(fn2));
        scripts.setupUnsavableTimer(TimerType::SIMULATION_TIME, 5, test2Id, retain(fn1));
        scripts.setupUnsavableTimer(TimerType::GAME_TIME, 5, test1Id, retain(fn1));
        scripts.setupUnsavableTimer(TimerType::SIMULATION_TIME, 15, test2Id, retain(fn1));

        EXPECT_EQ(counter1, 0);
        EXPECT_EQ(counter3, 0);

        scripts.processTimers(6, 4, 1.0);

        EXPECT_EQ(counter1, 1);
        EXPECT_EQ(counter3, 1);
        EXPECT_EQ(counter4, 0);

        scripts.processTimers(6, 8, 2.0);

        EXPECT_EQ(counter1, 2);
        EXPECT_EQ(counter2, 0);
        EXPECT_EQ(counter3, 1);
        EXPECT_EQ(counter4, 2);

        scripts.processTimers(11, 12, 3.0);

        EXPECT_EQ(counter1, 2);
        EXPECT_EQ(counter2, 2);
        EXPECT_EQ(counter3, 5);
        EXPECT_EQ(counter4, 5);

        testing::internal::CaptureStdout();
        ESM::LuaScripts data;
        scripts.save(data);
        scripts.load(data);
        scripts.registerTimerCallback(test1Id, "B", retain(fn4));
        EXPECT_EQ(internal::GetCapturedStdout(), "Test[test1.lua]:\tload\nTest[test2.lua]:\tload\n");

        testing::internal::CaptureStdout();
        scripts.processTimers(20, 20, 0);
        EXPECT_EQ(internal::GetCapturedStdout(), "Test[test1.lua] callTimer failed: Callback 'A' doesn't exist\n");

        EXPECT_EQ(counter1, 2);
        EXPECT_EQ(counter2, 2);
        EXPECT_EQ(counter3, 5);
        EXPECT_EQ(counter4, 25);

        // Test REAL_TIME timers
        int counter5 = 0, counter6 = 0;
        const auto fn5 = counterFunction(mLua.unsafeState(), counter5);
        const auto fn6 = counterFunction(mLua.unsafeState(), counter6);

        scripts.registerTimerCallback(test1Id, "RT1", retain(fn5));
        scripts.registerTimerCallback(test2Id, "RT2", retain(fn6));

        // Real-time timers should fire based on real time, independent of sim/game time
        addTimer(TimerType::REAL_TIME, 5, test1Id, "RT1", 1);
        scripts.setupUnsavableTimer(TimerType::REAL_TIME, 10, test2Id, retain(fn6));

        EXPECT_EQ(counter5, 0);
        EXPECT_EQ(counter6, 0);

        // Advance only simulation and game time (no real time change) - real timers should not fire
        scripts.processTimers(100, 100, 3);
        EXPECT_EQ(counter5, 0);
        EXPECT_EQ(counter6, 0);

        // Advance real time to 5 seconds
        scripts.processTimers(0, 0, 5);
        EXPECT_EQ(counter5, 1); // Real-time timer fires at 5 seconds
        EXPECT_EQ(counter6, 0); // Waits for 10 seconds

        // Advance real time to 10 seconds (total 10 seconds real time)
        scripts.processTimers(0, 0, 10);
        EXPECT_EQ(counter5, 1); // Already fired
        EXPECT_EQ(counter6, 1); // Real-time timer fires at 10 seconds
    }

    TEST_F(LuaScriptsContainerTest, CallbackWrapper)
    {
        auto* lua = mLua.unsafeState();
        StackGuard stack(lua);
        lua_newtable(lua);
        lua_pushliteral(lua, "some_script.lua");
        lua_setfield(lua, -2, LuaUtil::ScriptsContainer::sScriptDebugNameKey.data());
        LuaUtil::setScriptId(lua, -1, LuaUtil::ScriptId{ nullptr, 0 });
        lua_getglobal(lua, "print");
        const auto callback = LuaUtil::Callback::capture(lua, -1, -2);
        lua_pop(lua, 1);
        const auto invoke = [&](auto... args) {
            StackGuard callStack(lua);
            (lua_pushnumber(lua, args), ...);
            callback.invoke(lua, static_cast<int>(sizeof...(args)));
        };

        testing::internal::CaptureStdout();
        invoke(1.5);
        EXPECT_EQ(internal::GetCapturedStdout(), "1.5\n");

        testing::internal::CaptureStdout();
        invoke(1.5, 2.5);
        EXPECT_EQ(internal::GetCapturedStdout(), "1.5\t2.5\n");

        const Debug::Level level = std::exchange(Log::sMinDebugLevel, Debug::All);

        testing::internal::CaptureStdout();
        LuaUtil::setScriptId(lua, -1, std::nullopt);
        invoke(1.5, 2.5);
        EXPECT_EQ(internal::GetCapturedStdout(), "Ignored callback to the removed script some_script.lua\n");

        Log::sMinDebugLevel = level;
    }

    TEST_F(LuaScriptsContainerTest, LuaTimerSurvivesSaveAndLoad)
    {
        mLua.protectedStackCall([&](lua_State* lua) {
            LuaUtil::pushAsyncInitializer(lua, [] { return 0.; }, [] { return 0.; });
            mLua.addCommonPackage("numidium.async", lua, -1);
        });
        LuaUtil::ScriptsContainer scripts(&mLua, "Test");
        ASSERT_TRUE(scripts.addCustomScript(getId(nativeTimerPath)));
        scripts.processTimers(1, 0, 0);
        ESM::LuaScripts saved;
        scripts.save(saved);
        ASSERT_EQ(saved.mScripts.size(), 1);
        ASSERT_EQ(saved.mScripts.front().mTimers.size(), 1);
        EXPECT_EQ(saved.mScripts.front().mTimers.front().mCallbackName, "timer");

        scripts.load(saved);
        scripts.processTimers(2, 0, 0);
        ESM::LuaScripts reloaded;
        scripts.save(reloaded);
        ASSERT_EQ(reloaded.mScripts.size(), 1);
        EXPECT_TRUE(reloaded.mScripts.front().mTimers.empty());
        mLua.protectedStackCall([&](lua_State* lua) {
            LuaUtil::pushDeserialized(lua, reloaded.mScripts.front().mData);
            EXPECT_EQ(LuaUtil::Binding::checkInteger(lua, -1), 10);
        });
    }

    TEST_F(LuaScriptsContainerTest, Unload)
    {
        LuaUtil::ScriptTracker tracker;
        LuaUtil::ScriptsContainer scripts1(&mLua, "Test", &tracker, false);

        EXPECT_TRUE(scripts1.addCustomScript(*mCfg.findId(unloadPath)));
        EXPECT_EQ(tracker.size(), 1);

        mLua.protectedStackCall([&](lua_State* lua) {
            scripts1.receiveEvent("Set", serializeTable(lua, "return {x = 3, y = 2, z = 1}"));
            testing::internal::CaptureStdout();
            for (int i = 0; i < 600; ++i)
                tracker.unloadInactiveScripts(lua);
            EXPECT_EQ(tracker.size(), 0);
            scripts1.receiveEvent("Set", serializeTable(lua, "return {x = 10, y = 20, z = 30}"));
            EXPECT_EQ(internal::GetCapturedStdout(),
                "Test[unload.lua]:\tsaving\t3\t2\t1\n"
                "Test[unload.lua]:\tloaded\t3\t2\t0\n");
        });
        EXPECT_EQ(tracker.size(), 1);
        ESM::LuaScripts data;
        scripts1.save(data);
        EXPECT_EQ(tracker.size(), 1);
        mLua.protectedStackCall([&](lua_State* lua) {
            for (int i = 0; i < 600; ++i)
                tracker.unloadInactiveScripts(lua);
        });
        EXPECT_EQ(tracker.size(), 0);
        scripts1.load(data);
        EXPECT_EQ(tracker.size(), 0);
    }

    TEST_F(LuaScriptsContainerTest, LoadOrderChange)
    {
        LuaUtil::ScriptTracker tracker;
        LuaUtil::ScriptsContainer scripts1(&mLua, "Test", &tracker, false);
        LuaUtil::BasicSerializer serializer1;
        LuaUtil::BasicSerializer serializer2([](int contentFileIndex) -> int {
            if (contentFileIndex == 12)
                return 34;
            else if (contentFileIndex == 37)
                return 12;
            return contentFileIndex;
        });
        scripts1.setSerializer(&serializer1);
        scripts1.setSavedDataDeserializer(&serializer2);

        mLua.protectedStackCall([&](lua_State* lua) {
            lua_newtable(lua);
            LuaUtil::pushRefNumValue(lua, ESM::RefNum{ 42, 12 });
            LuaUtil::pushRefNumValue(lua, ESM::RefNum{ 13, 37 });
            lua_rawset(lua, -3);
            const auto serialized = LuaUtil::serialize(lua, -1, &serializer1);

            EXPECT_TRUE(scripts1.addCustomScript(*mCfg.findId(customDataPath), serialized));
            EXPECT_EQ(tracker.size(), 1);
            for (int i = 0; i < 600; ++i)
                tracker.unloadInactiveScripts(lua);
            EXPECT_EQ(tracker.size(), 0);
            scripts1.receiveEvent("WakeUp", {});
            EXPECT_EQ(tracker.size(), 1);
        });

        ESM::LuaScripts data1;
        ESM::LuaScripts data2;
        scripts1.save(data1);
        scripts1.load(data1);
        scripts1.save(data2);
        EXPECT_NE(data1.mScripts[0].mData, data2.mScripts[0].mData);

        mLua.protectedStackCall([&](lua_State* lua) {
            LuaUtil::pushDeserialized(lua, data2.mScripts[0].mData, &serializer1);
            ASSERT_TRUE(lua_istable(lua, -1));
            lua_pushnil(lua);
            ASSERT_NE(lua_next(lua, -2), 0);
            EXPECT_EQ(LuaUtil::readRefNumValue(lua, -2), (ESM::RefNum{ 42, 34 }));
            EXPECT_EQ(LuaUtil::readRefNumValue(lua, -1), (ESM::RefNum{ 13, 12 }));
        });
    }

    TEST_F(LuaScriptsContainerTest, ScriptOrderChange)
    {
        LuaUtil::ScriptsContainer scripts1(&mLua, "Test");
        scripts1.setAutoStartConf(mCfg.getLocalConf(ESM::REC_NPC_, ESM::RefId(), ESM::RefNum()));
        scripts1.addAutoStartedScripts();
        const int scriptId = getId(test1Path);
        EXPECT_TRUE(scripts1.addCustomScript(scriptId));

        ESM::LuaScripts data;
        scripts1.save(data);

        ESM::LuaScriptsCfg cfg;
        LuaUtil::parseNumidiumScripts(cfg, R"X(
CUSTOM, NPC: loadSave2.lua
NPC: loadSave1.lua
CUSTOM: test1.lua
)X");
        mCfg.init(std::move(cfg), true);

        LuaUtil::ScriptsContainer scripts2(&mLua, "Test");
        scripts2.setAutoStartConf(mCfg.getLocalConf(ESM::REC_NPC_, ESM::RefId(), ESM::RefNum()));
        scripts2.load(data);

        const int newScriptId = getId(test1Path);
        EXPECT_NE(scriptId, newScriptId);
        EXPECT_EQ(newScriptId, 2);
        EXPECT_TRUE(scripts2.hasScript(newScriptId));
    }
}
