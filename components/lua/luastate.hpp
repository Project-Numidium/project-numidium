#ifndef COMPONENTS_LUA_LUASTATE_H
#define COMPONENTS_LUA_LUASTATE_H

#include <filesystem>
#include <map>
#include <optional>

#include <components/vfs/pathutil.hpp>

#include "binding.hpp"
#include "configuration.hpp"
#include "luastateptr.hpp"

namespace VFS
{
    class Manager;
}

namespace LuaUtil
{

    std::string getLuaVersion();

    class ScriptsContainer;
    struct ScriptId
    {
        ScriptsContainer* mContainer = nullptr;
        int mIndex = -1; // index in LuaUtil::ScriptsConfiguration
    };

    std::optional<ScriptId> readScriptId(lua_State* lua, int hiddenData);
    void setScriptId(lua_State* lua, int hiddenData, std::optional<ScriptId> id);

    struct LuaStateSettings
    {
        uint64_t mInstructionLimit = 0; // 0 is unlimited
        uint64_t mMemoryLimit = 0; // 0 is unlimited
        uint64_t mSmallAllocMaxSize = 1024 * 1024; // big default value efficiently disables memory tracking
        bool mLogMemoryUsage = false;
    };

    // Holds Lua state.
    // Provides additional features:
    //   - Load scripts from the virtual filesystem;
    //   - Caching of loaded scripts;
    //   - Disable unsafe Lua functions;
    //   - Run every instance of every script in a separate sandbox;
    //   - Forbid any interactions between sandboxes except than via provided API;
    //   - Access to common read-only resources from different sandboxes;
    //   - Replace standard `require` with a safe version that allows to search
    //         Lua libraries (only source, no dll's) in the virtual filesystem;
    //   - Make `print` to add the script name to every message and
    //         write to the Log rather than directly to stdout;
    class LuaState
    {
    public:
        explicit LuaState(const VFS::Manager* vfs, const ScriptsConfiguration* conf,
            const LuaStateSettings& settings = LuaStateSettings{});
        LuaState(const LuaState&) = delete;
        LuaState(LuaState&&) = delete;

        lua_State* unsafeState() const { return mLuaState.get(); }

        static void callScript(ScriptId scriptId, lua_State* lua, int args, int results);

        void pushSandboxResult(const VFS::Path::Normalized& path, const std::string& envName = "unnamed",
            const std::map<std::string, Binding::RegistryRef>& packages = {},
            const Binding::RegistryRef& hiddenData = {},
            const std::map<std::string, Binding::RegistryRef>& globals = {});

        template <class Function>
        void protectedStackCall(Function&& function) const
        {
            auto call = [&function](lua_State* lua) { function(lua); };
            Binding::protectedCall(
                unsafeState(), [](lua_State* lua, void* data) { (*static_cast<decltype(call)*>(data))(lua); }, &call);
        }

        // Can be used by a C++ function that is called from Lua to get the Lua traceback.
        // Makes no sense if called not from Lua code.
        // Note: It is a slow function, should be used for debug purposes only.
        std::string debugTraceback();

        // Registers a package that will be available from every sandbox via `require(name)`.
        // Functions initialize a package once per sandbox. Tables are wrapped in read-only userdata.
        void addCommonPackage(std::string packageName, lua_State* lua, int index);

        void dropScriptCache() { mCompiledScripts.clear(); }

        const ScriptsConfiguration& getConfiguration() const { return *mConf; }

        // Load internal Lua library. All libraries are loaded in one sandbox and shouldn't be exposed to scripts
        // directly.
        void addInternalLibSearchPath(const std::filesystem::path& path) { mLibSearchPaths.push_back(path); }
        void pushInternalLibResult(std::string_view libName);

        uint64_t getTotalMemoryUsage() const;
        uint64_t getSmallAllocMemoryUsage() const;
        uint64_t getMemoryUsageByScriptIndex(unsigned id) const
        {
            return id < mMemoryUsage.size() ? mMemoryUsage[id] : 0;
        }

        const LuaStateSettings& getSettings() const { return mSettings; }

        // Note: Lua profiler can not be re-enabled after disabling.
        static void disableProfiler() { sProfilerEnabled = false; }
        static bool isProfilerEnabled() { return sProfilerEnabled; }

    private:
        void pushScript(lua_State* lua, const VFS::Path::Normalized& path);
        void pushInternalLib(lua_State* lua, std::string_view libName);
        void pushEnvironment(lua_State* lua);
        static void countHook(lua_State* state);
        static bool allowAllocation(lua_State* lua, size_t oldSize, size_t newSize);
        void recordAllocation(void* oldBlock, void* newBlock, size_t newSize) noexcept;

        static LuaStatePtr createLuaRuntime();

        struct AllocOwner
        {
            std::shared_ptr<ScriptsContainer*> mContainer;
            int mScriptIndex;
            size_t mSize;
        };

        const LuaStateSettings mSettings;

        // Needed to track resource usage per script, must be initialized before mLuaHolder.
        std::vector<ScriptId> mActiveScriptIdStack;
        uint64_t mWatchdogInstructionCounter = 0;
        std::map<void*, AllocOwner> mBigAllocOwners;
        uint64_t mLargeAllocationBytes = 0;
        std::vector<int64_t> mMemoryUsage;

        // Registry references must be released before the VM closes.
        LuaStatePtr mLuaState;

        const ScriptsConfiguration* mConf;
        Binding::RegistryRef mSandboxEnv;
        std::map<VFS::Path::Normalized, std::string> mCompiledScripts;
        std::map<std::string, Binding::RegistryRef> mCommonPackages;
        const VFS::Manager* mVFS;
        std::vector<std::filesystem::path> mLibSearchPaths;

        static bool sProfilerEnabled;
    };

}

#endif // COMPONENTS_LUA_LUASTATE_H
