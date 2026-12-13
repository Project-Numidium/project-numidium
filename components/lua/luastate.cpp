#include "luastate.hpp"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <utility>

#include <components/debug/debuglog.hpp>
#include <components/files/conversion.hpp>
#include <components/vfs/manager.hpp>

#include "luastateptr.hpp"
#include "readonly.hpp"
#include "scriptscontainer.hpp"
#include "utf8.hpp"

namespace LuaUtil
{
    std::optional<ScriptId> readScriptId(lua_State* lua, int hiddenData)
    {
        if (!lua_istable(lua, hiddenData))
            return std::nullopt;
        lua_getfield(lua, hiddenData, ScriptsContainer::sScriptIdKey.data());
        const auto* id = lua_type(lua, -1) == LUA_TUSERDATA && lua_objlen(lua, -1) == sizeof(ScriptId)
            ? static_cast<const ScriptId*>(lua_touserdata(lua, -1))
            : nullptr;
        const auto result = id ? std::optional(*id) : std::nullopt;
        lua_pop(lua, 1);
        return result;
    }

    void setScriptId(lua_State* lua, int hiddenData, std::optional<ScriptId> id)
    {
        hiddenData = Binding::absoluteIndex(lua, hiddenData);
        if (id)
            std::construct_at(static_cast<ScriptId*>(lua_newuserdata(lua, sizeof(ScriptId))), *id);
        else
            lua_pushnil(lua);
        lua_setfield(lua, hiddenData, ScriptsContainer::sScriptIdKey.data());
    }
    static VFS::Path::Normalized packageNameToVfsPath(std::string_view packageName, const VFS::Manager& vfs)
    {
        std::string pathValue(packageName);
        std::replace(pathValue.begin(), pathValue.end(), '.', '/');
        VFS::Path::Normalized pathWithInit(pathValue + "/init.lua");
        pathValue.append(".lua");
        VFS::Path::Normalized path(pathValue);
        if (vfs.exists(path))
            return path;
        else if (vfs.exists(pathWithInit))
            return pathWithInit;
        else
            throw std::runtime_error("module not found: " + std::string(packageName));
    }

    static std::filesystem::path packageNameToPath(
        std::string_view packageName, const std::vector<std::filesystem::path>& searchDirs)
    {
        std::string path(packageName);
        std::replace(path.begin(), path.end(), '.', '/');
        std::string pathWithInit = path + "/init.lua";
        path.append(".lua");
        for (const auto& base : searchDirs)
        {
            std::filesystem::path p1 = base / path;
            if (std::filesystem::exists(p1))
                return p1;
            std::filesystem::path p2 = base / pathWithInit;
            if (std::filesystem::exists(p2))
                return p2;
        }
        throw std::runtime_error("module not found: " + std::string(packageName));
    }

    static const std::string safeFunctions[] = { "assert", "error", "ipairs", "next", "pairs", "pcall", "select",
        "tonumber", "tostring", "type", "unpack", "xpcall", "rawequal", "rawget", "rawset", "setmetatable" };
    static const std::string safePackages[] = { "coroutine", "math", "string", "table", "utf8" };

    static constexpr int64_t countHookStep = 1000;

    bool LuaState::sProfilerEnabled = true;

    void LuaState::countHook(lua_State* state)
    {
        auto* callbacks = lua_callbacks(state);
        callbacks->instructionCountdown = countHookStep;
        auto* self = static_cast<LuaState*>(callbacks->userdata);
        if (self->mActiveScriptIdStack.empty())
            return;
        const ScriptId& activeScript = self->mActiveScriptIdStack.back();
        activeScript.mContainer->addInstructionCount(activeScript.mIndex, countHookStep);
        self->mWatchdogInstructionCounter += countHookStep;
        if (self->mSettings.mInstructionLimit > 0
            && self->mWatchdogInstructionCounter > self->mSettings.mInstructionLimit)
        {
            lua_pushstring(state,
                "Lua instruction count exceeded, probably an infinite loop in a script. "
                "To change the limit set \"[Lua] instruction limit per call\" in settings.cfg");
            lua_error(state);
        }
    }

    bool LuaState::allowAllocation(lua_State* lua, size_t oldSize, size_t newSize)
    {
        const auto& self = *static_cast<const LuaState*>(lua_callbacks(lua)->userdata);
        const auto limit = self.mSettings.mMemoryLimit;
        const auto small = self.mSettings.mSmallAllocMaxSize;
        const auto total = lua_totalbytes(lua, -1);
        return limit == 0 || newSize <= small || newSize <= oldSize || total - oldSize + newSize <= limit;
    }

    void LuaState::recordAllocation(void* oldBlock, void* newBlock, size_t newSize) noexcept
    {
        if ((!oldBlock || mBigAllocOwners.empty()) && newSize <= mSettings.mSmallAllocMaxSize)
            return;
        // These callbacks run while the VM is updating its heap. Bookkeeping must not throw into Luau.
        try
        {
            auto entry = mBigAllocOwners.extract(oldBlock);
            AllocOwner owner{ nullptr, -1, 0 };
            if (entry)
                owner = std::move(entry.mapped());
            else if (!mActiveScriptIdStack.empty())
            {
                const auto& id = mActiveScriptIdStack.back();
                owner.mContainer = id.mContainer->mThis;
                owner.mScriptIndex = id.mIndex;
            }
            if (owner.mSize == 0 && newSize <= mSettings.mSmallAllocMaxSize)
                return;

            const auto size = newSize > mSettings.mSmallAllocMaxSize ? newSize : 0;
            const auto delta = static_cast<int64_t>(size) - static_cast<int64_t>(owner.mSize);
            mLargeAllocationBytes += delta;
            if (owner.mScriptIndex >= 0)
            {
                if (static_cast<size_t>(owner.mScriptIndex) >= mMemoryUsage.size())
                    mMemoryUsage.resize(owner.mScriptIndex + 1);
                mMemoryUsage[owner.mScriptIndex] += delta;
            }
            if (owner.mContainer && *owner.mContainer)
                (*owner.mContainer)->addMemoryUsage(owner.mScriptIndex, delta);
            if (size != 0)
            {
                owner.mSize = size;
                if (entry)
                {
                    entry.key() = newBlock;
                    entry.mapped() = std::move(owner);
                    mBigAllocOwners.insert(std::move(entry));
                }
                else
                    mBigAllocOwners.emplace(newBlock, std::move(owner));
            }
        }
        catch (...)
        {
            // The logical allocation limit is enforced independently of profiling.
        }
    }

    LuaStatePtr LuaState::createLuaRuntime()
    {
        LuaStatePtr state(luaL_newstate());
        if (state == nullptr)
            throw std::runtime_error("Failed to create Lua runtime");
        return state;
    }

    namespace
    {

        void runChunk(lua_State* lua, std::string_view source)
        {
            Binding::loadText(lua, source, "OpenMW Lua initialization");
            Binding::call(lua, 0, 0);
        }
    }

    LuaState::LuaState(const VFS::Manager* vfs, const ScriptsConfiguration* conf, const LuaStateSettings& settings)
        : mSettings(settings)
        , mLuaState(createLuaRuntime())
        , mConf(conf)
        , mVFS(vfs)
    {
        auto* callbacks = lua_callbacks(unsafeState());
        callbacks->userdata = this;
        if (sProfilerEnabled)
        {
            callbacks->instruction = &countHook;
            if (mSettings.mMemoryLimit != 0)
                callbacks->allowAllocation = &allowAllocation;
            callbacks->onallocate = [](lua_State* lua, void* block, size_t, size_t size, uint8_t, int, int) {
                static_cast<LuaState*>(lua_callbacks(lua)->userdata)->recordAllocation(nullptr, block, size);
            };
            callbacks->onfree = [](lua_State* lua, void* block) {
                static_cast<LuaState*>(lua_callbacks(lua)->userdata)->recordAllocation(block, nullptr, 0);
            };
            callbacks->reallocated = [](lua_State* lua, void* oldBlock, void* newBlock, size_t size) {
                static_cast<LuaState*>(lua_callbacks(lua)->userdata)->recordAllocation(oldBlock, newBlock, size);
            };
        }

        protectedStackCall([this](lua_State* lua) {
            using namespace Binding;
            luaL_openlibs(lua);

            lua_getglobal(lua, "math");
            lua_getfield(lua, -1, "randomseed");
            lua_pushnumber(lua, static_cast<unsigned>(std::time(nullptr)));
            call(lua, 1, 0);
            setFunction<+[](lua_State*) -> int { return 0; }>(lua, "randomseed");
            lua_pop(lua, 1);

            LuaUtf8::pushPackage(lua);
            lua_setglobal(lua, "utf8");

            pushFunction<+[](lua_State* state) -> int {
                Log(Debug::Info) << checkString(state, 1);
                return 0;
            }>(lua);
            lua_setglobal(lua, "writeToLog");

            pushFunction<+[](lua_State* state) -> int {
                lua_pushvalue(state, 1);
                lua_setfenv(state, 2);
                return 0;
            }>(lua);
            lua_setglobal(lua, "setEnvironment");

            lua_pushlightuserdata(lua, this);
            pushFunction<+[](lua_State* state) -> int {
                auto& self = *static_cast<LuaState*>(lua_touserdata(state, lua_upvalueindex(1)));
                const auto name = checkString(state, 1);
                if (!self.mVFS)
                    throw std::runtime_error("module not found: " + std::string(name));
                self.pushScript(state, packageNameToVfsPath(name, *self.mVFS));
                return 1;
            }>(lua, 1);
            lua_setglobal(lua, "loadFromVFS");

            lua_pushlightuserdata(lua, this);
            pushFunction<+[](lua_State* state) -> int {
                auto& self = *static_cast<LuaState*>(lua_touserdata(state, lua_upvalueindex(1)));
                self.pushInternalLib(state, checkString(state, 1));
                return 1;
            }>(lua, 1);
            lua_setglobal(lua, "loadInternalLib");

            lua_getglobal(lua, "table");
            lua_getglobal(lua, "unpack");
            if (lua_isnil(lua, -1))
            {
                lua_getfield(lua, -2, "unpack");
                lua_setglobal(lua, "unpack");
            }
            else
            {
                lua_getfield(lua, -2, "unpack");
                if (lua_isnil(lua, -1))
                {
                    lua_pushvalue(lua, -2);
                    lua_setfield(lua, -4, "unpack");
                }
                lua_pop(lua, 1);
            }
            lua_pop(lua, 2);
            runChunk(lua, R"(
                local _pairs = pairs
                local _ipairs = ipairs
                -- script environments, sandboxed strings and ui.content set __metatable, so
                -- getmetatable returns false here rather than nil or a table
                pairs = function(v)
                    local meta = getmetatable(v)
                    local override = meta and rawget(meta, '__pairs')
                    return (override or _pairs)(v)
                end
                ipairs = function(v)
                    local meta = getmetatable(v)
                    local override = meta and rawget(meta, '__ipairs')
                    return (override or _ipairs)(v)
                end
            )");

            runChunk(lua, R"(
                local printToLog = function(...)
                    local strs = {}
                    for i = 1, select('#', ...) do
                        strs[i] = tostring(select(i, ...))
                    end
                    return writeToLog(table.concat(strs, '\t'))
                end
                printGen = function(name) return function(...) return printToLog(name, ...) end end

                function requireGen(env, loaded, loadFn)
                    return function(packageName)
                        local p = loaded[packageName]
                        if p == nil then
                            local loader = loadFn(packageName)
                            setEnvironment(env, loader)
                            p = loader(packageName)
                            loaded[packageName] = p
                        end
                        return p
                    end
                end

                function createStrictIndexFn(tbl)
                    return function(_, key)
                        local res = tbl[key]
                        if res ~= nil then
                            return res
                        else
                            error('Key not found: '..tostring(key), 2)
                        end
                    end
                end
                function pairsForReadOnly(v)
                    local nextFn, t, firstKey = pairs(getmetatable(v).t)
                    return function(_, k) return nextFn(t, k) end, v, firstKey
                end
                function ipairsForReadOnly(v)
                    local nextFn, t, firstKey = ipairs(getmetatable(v).t)
                    return function(_, k) return nextFn(t, k) end, v, firstKey
                end
                function lenForReadOnly(v)
                    return #getmetatable(v).t
                end
                local function nextForArray(array, index)
                    index = (index or 0) + 1
                    if index <= #array then
                        return index, array[index]
                    end
                end
                function ipairsForArray(array)
                    return nextForArray, array, 0
                end

                getmetatable('').__metatable = false
                getSafeMetatable = function(v)
                    if type(v) ~= 'table' then error('getmetatable is allowed only for tables', 2) end
                    return getmetatable(v)
                end
            )");

            lua_newtable(lua);
            const int sandbox = lua_gettop(lua);
            lua_getglobal(lua, "_VERSION");
            lua_setfield(lua, sandbox, "_VERSION");
            for (const std::string& name : safeFunctions)
            {
                lua_getglobal(lua, name.c_str());
                if (lua_isnil(lua, -1))
                    throw std::logic_error("Lua function not found: " + name);
                lua_setfield(lua, sandbox, name.c_str());
            }
            for (const std::string& name : safePackages)
            {
                lua_getglobal(lua, name.c_str());
                if (lua_isnil(lua, -1))
                    throw std::logic_error("Lua package not found: " + name);
                wrapReadOnly(lua);
                addCommonPackage(name, lua, -1);
                lua_setfield(lua, sandbox, name.c_str());
            }
            lua_getglobal(lua, "getSafeMetatable");
            lua_setfield(lua, sandbox, "getmetatable");

            lua_getglobal(lua, "os");
            lua_newtable(lua);
            for (const char* name : { "date", "difftime", "time" })
            {
                lua_getfield(lua, -2, name);
                lua_setfield(lua, -2, name);
            }
            lua_remove(lua, -2);
            wrapReadOnly(lua);
            addCommonPackage("os", lua, -1);
            lua_setfield(lua, sandbox, "os");

            mSandboxEnv = RegistryRef(lua, sandbox);
            lua_pop(lua, 1);
        });
    }

    std::string LuaState::debugTraceback()
    {
        lua_State* lua = unsafeState();
        Binding::StackGuard stack(lua);
        lua_getglobal(lua, "debug");
        lua_getfield(lua, -1, "traceback");
        Binding::call(lua, 0, 1);
        return std::string(Binding::checkString(lua, -1));
    }

    uint64_t LuaState::getTotalMemoryUsage() const
    {
        return lua_totalbytes(unsafeState(), -1);
    }

    uint64_t LuaState::getSmallAllocMemoryUsage() const
    {
        if (!sProfilerEnabled)
            return 0;
        const uint64_t total = getTotalMemoryUsage();
        return total > mLargeAllocationBytes ? total - mLargeAllocationBytes : 0;
    }

    void LuaState::addCommonPackage(std::string packageName, lua_State* lua, int index)
    {
        lua_pushvalue(lua, index);
        if (lua_istable(lua, -1))
            wrapReadOnly(lua);
        mCommonPackages.insert_or_assign(std::move(packageName), Binding::RegistryRef(lua, -1));
        lua_pop(lua, 1);
    }

    void LuaState::pushEnvironment(lua_State* lua)
    {
        lua_newtable(lua);
        lua_newtable(lua);
        mSandboxEnv.push(lua);
        lua_setfield(lua, -2, "__index");
        lua_setmetatable(lua, -2);
    }

    void LuaState::pushInternalLibResult(std::string_view libName)
    {
        lua_State* lua = unsafeState();
        pushInternalLib(lua, libName);
        pushEnvironment(lua);
        const int environment = lua_gettop(lua);
        lua_getglobal(lua, "requireGen");
        lua_pushvalue(lua, environment);
        lua_newtable(lua);
        mSandboxEnv.push(lua);
        for (const std::string& name : safePackages)
        {
            lua_getfield(lua, -1, name.c_str());
            lua_setfield(lua, -3, name.c_str());
        }
        lua_pop(lua, 1);
        lua_getglobal(lua, "loadInternalLib");
        Binding::call(lua, 3, 1);
        lua_setfield(lua, environment, "require");
        lua_setfenv(lua, -2);
        Binding::call(lua, 0, 1);
    }

    void LuaState::pushSandboxResult(const VFS::Path::Normalized& path, const std::string& envName,
        const std::map<std::string, Binding::RegistryRef>& packages, const Binding::RegistryRef& hiddenData,
        const std::map<std::string, Binding::RegistryRef>& globals)
    {
        lua_State* lua = unsafeState();
        pushScript(lua, path);
        const int script = lua_gettop(lua);
        pushEnvironment(lua);
        const int environment = lua_gettop(lua);
        lua_getmetatable(lua, environment);
        lua_pushboolean(lua, false);
        lua_setfield(lua, -2, "__metatable");
        lua_pop(lua, 1);

        lua_getglobal(lua, "printGen");
        Binding::pushString(lua, envName + ':');
        Binding::call(lua, 1, 1);
        lua_setfield(lua, environment, "print");
        lua_pushvalue(lua, environment);
        lua_setfield(lua, environment, "_G");

        hiddenData.push(lua);
        const ScriptId id = readScriptId(lua, -1).value_or(ScriptId{});
        lua_pop(lua, 1);
        lua_newtable(lua);
        const int loaded = lua_gettop(lua);
        const auto addPackage = [&](std::string_view name) {
            if (lua_type(lua, -1) == LUA_TFUNCTION)
            {
                hiddenData.push(lua);
                callScript(id, lua, 1, 1);
            }
            Binding::pushString(lua, name);
            lua_insert(lua, -2);
            lua_rawset(lua, loaded);
        };
        for (const auto& [name, value] : mCommonPackages)
        {
            value.push(lua);
            addPackage(name);
        }
        for (const auto& [name, value] : packages)
        {
            value.push(lua);
            addPackage(name);
        }

        lua_getglobal(lua, "requireGen");
        lua_pushvalue(lua, environment);
        lua_pushvalue(lua, loaded);
        lua_getglobal(lua, "loadFromVFS");
        Binding::call(lua, 3, 1);
        lua_setfield(lua, environment, "require");
        lua_pop(lua, 1);

        for (const auto& [name, factory] : globals)
        {
            factory.push(lua);
            hiddenData.push(lua);
            lua_getfield(lua, environment, "require");
            callScript(id, lua, 2, 1);
            lua_setfield(lua, environment, name.c_str());
        }

        lua_setfenv(lua, script);
        callScript(id, lua, 0, 1);
    }

    void LuaState::callScript(ScriptId scriptId, lua_State* lua, int args, int results)
    {
        if (!sProfilerEnabled || !scriptId.mContainer)
            return Binding::call(lua, args, results);
        auto* callbacks = lua_callbacks(lua);
        auto* state = static_cast<LuaState*>(callbacks->userdata);
        state->mActiveScriptIdStack.push_back(scriptId);
        const auto previousCount = std::exchange(state->mWatchdogInstructionCounter, 0);
        const auto previousCountdown = std::exchange(callbacks->instructionCountdown, static_cast<int>(countHookStep));
        struct Restore
        {
            LuaState& mState;
            lua_Callbacks& mCallbacks;
            uint64_t mCount;
            int mCountdown;
            ~Restore()
            {
                mState.mActiveScriptIdStack.pop_back();
                mState.mWatchdogInstructionCounter = mCount;
                mCallbacks.instructionCountdown = mCountdown;
            }
        } restore{ *state, *callbacks, previousCount, previousCountdown };
        Binding::call(lua, args, results);
    }

    void LuaState::pushScript(lua_State* lua, const VFS::Path::Normalized& path)
    {
        const auto iter = mCompiledScripts.find(path);
        if (iter != mCompiledScripts.end())
        {
            Binding::loadBytecode(lua, iter->second, path.value().c_str());
            return;
        }

        const std::string source(std::istreambuf_iterator<char>(*mVFS->get(path)), {});
        auto bytecode = Binding::compile(source);
        Binding::loadBytecode(lua, bytecode, path.value().c_str());
        mCompiledScripts.emplace(path, std::move(bytecode));
    }

    void LuaState::pushInternalLib(lua_State* lua, std::string_view libName)
    {
        const auto path = packageNameToPath(libName, mLibSearchPaths);
        std::ifstream stream(path);
        const std::string source(std::istreambuf_iterator<char>(stream), {});
        Binding::loadText(lua, source, Files::pathToUnicodeString(path).c_str());
    }

    std::string getLuaVersion()
    {
        return "Luau (" OPENMW_LUAU_REVISION ")";
    }

}
