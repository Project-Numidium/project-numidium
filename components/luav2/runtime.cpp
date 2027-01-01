#include "runtime.hpp"

#include "bundle.hpp"
#include "call.hpp"
#include "datatypes/math.hpp"
#include "gameidentity.hpp"
#include "gameservices.hpp"
#include "signal.hpp"
#include "worldbindings.hpp"

#include <components/debug/debuglog.hpp>
#include <components/lua/luastateptr.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <algorithm>
#include <deque>
#include <map>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        void instructionLimit(lua_State* lua)
        {
            // Keep the limit in force if a script tries to catch it with pcall.
            lua_callbacks(lua)->instructionCountdown = 1;
            luaL_error(lua, "Luau instruction limit exceeded");
        }

        bool allowAllocation(lua_State* lua, std::size_t oldSize, std::size_t newSize)
        {
            constexpr std::size_t memoryLimit = 32 * 1024 * 1024;
            if (newSize <= oldSize || lua_callbacks(lua)->instructionCountdown == 0)
                return true;
            return newSize <= memoryLimit && lua_totalbytes(lua, -1) - oldSize <= memoryLimit - newSize;
        }

        void finishTable(lua_State* lua, const char* name)
        {
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, name);
        }
    }

    struct Runtime::Impl
    {
        Impl(Role role, std::shared_ptr<const Bundle> scripts, Impl* parent = nullptr)
            : mRole(role)
            , mScripts(std::move(scripts))
            , mLua(parent ? parent->mLua : std::shared_ptr<lua_State>(luaL_newstate(), LuaUtil::CloseLuaState{}))
        {
            if (!mScripts)
                throw std::invalid_argument("Luau runtime requires a script bundle");
            if (!mLua)
                throw std::runtime_error("Could not create Luau VM");

            lua_State* lua = mLua.get();
            StackGuard guard(lua);
            if (!parent)
                initializeVm(lua);

            lua_newtable(lua);
            registerRunService(lua);
            // The application provides only the spatial playback capability to ordinary CLIENT scripts.
            if (parent && role == Role::Client)
            {
                parent->mServices.push(lua);
                lua_getfield(lua, -1, "SoundService");
                lua_setfield(lua, -3, "SoundService");
                lua_pop(lua, 1);
            }
            lua_newtable(lua);
            lua_pushlightuserdata(lua, this);
            setFunction<hasFile>(lua, "HasFile", 1);
            lua_pushlightuserdata(lua, this);
            setFunction<getGameId>(lua, "GetGameId", 1);
            finishTable(lua, "ContentService");
            mServices = RegistryRef(lua, -1);
        }

        void initializeVm(lua_State* lua)
        {
            auto* callbacks = lua_callbacks(lua);
            callbacks->instruction = instructionLimit;
            callbacks->allowAllocation = allowAllocation;

            // The default 200% goal can run into the hard limit before collecting
            // transient allocations when a VM retains more than half its budget.
            lua_gc(lua, LUA_GCSETGOAL, 150);
            lua_gc(lua, LUA_GCSETSTEPMUL, 250);

            luaL_openlibs(lua);
            for (const char* name : { "os", "debug", "getfenv", "setfenv", "newproxy" })
            {
                lua_pushnil(lua);
                lua_setglobal(lua, name);
            }
            lua_pushstring(lua, roleName());
            pushFunction<print>(lua, 1);
            lua_setglobal(lua, "print");

            Math::initialize(lua);
            luaL_sandbox(lua);
        }

        const char* roleName() const { return mRole == Role::Client ? "Client" : "Server"; }

        void registerRunService(lua_State* lua)
        {
            lua_newtable(lua);
            lua_pushstring(lua, roleName());
            lua_setfield(lua, -2, "Role");
            mStopping.push(lua);
            lua_setfield(lua, -2, "Stopping");
            mStep.push(lua);
            lua_setfield(lua, -2, mRole == Role::Client ? "PreRender" : "Heartbeat");
            finishTable(lua, "RunService");
        }

        void pushDefaultBindings(lua_State* lua)
        {
            lua_newtable(lua);
            Math::registerTypes(lua);
            mServices.push(lua);
            publishGameServices(lua);
            finishTable(lua, "Services");
            if (mWorld)
                mWorld->registerGame(lua, *mScripts);
            if (mRole == Role::Client)
            {
                lua_newtable(lua);
                lua_getfield(lua, -2, "Services");
                lua_getfield(lua, -1, "RunService");
                lua_getfield(lua, -1, "PreRender");
                lua_setfield(lua, -4, "OnFrame");
                lua_pop(lua, 2);
                finishTable(lua, "Events");
            }
            lua_setreadonly(lua, -1, true);
        }

        void begin()
        {
            if (mState != State::Configuring)
                throw std::logic_error("Luau runtime already started");
            mState = State::Starting;
        }

        void start()
        {
            begin();
            lua_State* lua = mLua.get();
            StackGuard guard(lua);
            pushDefaultBindings(lua);
            mNumidium = RegistryRef(lua, -1);
            for (const auto& source : mScripts->mSources)
            {
                if (!isEntry(source.mKind, mRole))
                    continue;
                try
                {
                    runProtected(lua, [&](lua_State* state) { execute(state, source, 0); });
                }
                catch (const std::exception& e)
                {
                    throw std::runtime_error(std::string(roleName()) + " " + source.mPath + ": " + e.what());
                }
            }
            mState = State::Running;
        }

        void startEntry(const Source& entry, const Bindings& bindings)
        {
            if (!isEntry(entry.mKind, mRole))
                throw std::invalid_argument("Wrong role for " + entry.mPath);
            begin();
            runProtected(mLua.get(), [&](lua_State* lua) {
                pushRequire(lua, entry);
                const int require = lua_gettop(lua);
                bindings(lua, require);
                if (lua_gettop(lua) != require + 1 || !lua_istable(lua, -1))
                    throw std::logic_error("Expected a single Numidium table for " + entry.mPath);
                lua_setreadonly(lua, -1, true);
                mNumidium = RegistryRef(lua, -1);
                execute(lua, entry, 0);
            });
            mState = State::Running;
        }

        void pushRequire(lua_State* lua, const Source& source)
        {
            lua_pushlightuserdata(lua, this);
            pushString(lua, source.mPackage);
            pushFunction<requireModule>(lua, 2);
        }

        void execute(lua_State* lua, const Source& source, int results)
        {
            loadText(lua, source.mText, source.mPath.c_str());
            // Capture the declaring package in require, including for calls made later from event handlers.
            lua_newtable(lua);
            pushRequire(lua, source);
            lua_setfield(lua, -2, "require");
            mNumidium.push(lua);
            lua_setfield(lua, -2, "Numidium");
            lua_newtable(lua);
            lua_pushvalue(lua, LUA_GLOBALSINDEX);
            lua_setfield(lua, -2, "__index");
            lua_pushboolean(lua, false);
            lua_setfield(lua, -2, "__metatable");
            lua_setmetatable(lua, -2);
            lua_setreadonly(lua, -1, true);
            lua_setfenv(lua, -2);
            call(lua, 0, results);
        }

        static Impl& runtime(lua_State* lua) { return *static_cast<Impl*>(lua_touserdata(lua, lua_upvalueindex(1))); }

        static int print(lua_State* lua)
        {
            std::string line = std::string("[Luau ") + lua_tostring(lua, lua_upvalueindex(1)) + "] ";
            const int count = lua_gettop(lua);
            for (int index = 1; index <= count && line.size() < 4096; ++index)
            {
                if (index > 1)
                    line += '\t';
                std::size_t size = 0;
                const char* text = luaL_tolstring(lua, index, &size);
                line.append(text, std::min(size, 4096 - line.size()));
                lua_pop(lua, 1);
            }
            Log(Debug::Info) << line;
            return 0;
        }

        static int getGameId(lua_State* lua)
        {
            pushString(lua, gameId(runtime(lua).mScripts->mContentNames));
            return 1;
        }

        static int hasFile(lua_State* lua)
        {
            const auto name = checkString(lua, 1);
            lua_pushboolean(lua, std::ranges::any_of(runtime(lua).mScripts->mContentNames, [&](const auto& file) {
                return Misc::StringUtils::ciEqual(file, name);
            }));
            return 1;
        }

        static int requireModule(lua_State* lua)
        {
            auto& self = runtime(lua);
            const auto name = checkString(lua, 1);
            if (name.empty() || name.size() > 512)
                throw std::invalid_argument("Expected a Luau module name");
            std::string path(name);
            std::ranges::replace(path, '.', '/');
            path += ".lua";
            const auto& sources = self.mScripts->mSources;
            const auto module = std::ranges::find(sources, path, &Source::mPath);
            const auto package = checkString(lua, lua_upvalueindex(2));
            if (module == sources.end() || !isModule(module->mKind, self.mRole)
                || (module->mKind != ScriptKind::Shared && module->mPackage != package))
                throw std::runtime_error("Module unavailable in this role or package: " + path);

            auto [entry, added] = self.mModules.try_emplace(path);
            if (!added)
            {
                if (!entry->second)
                    throw std::runtime_error("Circular require: " + path);
                entry->second.push(lua);
                return 1;
            }

            try
            {
                self.execute(lua, *module, 1);
                if (lua_isnil(lua, -1))
                    throw std::runtime_error("Luau module must return a value: " + path);
                entry->second = RegistryRef(lua, -1);
                return 1;
            }
            catch (...)
            {
                self.mModules.erase(entry);
                throw;
            }
        }

        enum class State
        {
            Configuring,
            Starting,
            Running
        };

        Role mRole;
        State mState = State::Configuring;
        std::shared_ptr<const Bundle> mScripts;
        // Release every registry reference before closing the VM.
        std::shared_ptr<lua_State> mLua;
        std::unique_ptr<WorldBindings> mWorld;
        RegistryRef mServices;
        RegistryRef mNumidium;
        std::map<std::string, RegistryRef> mModules;
        RuntimeSignal mStep;
        RuntimeSignal mStopping;
        std::deque<RuntimeSignal> mSignals;
    };

    Runtime::Runtime(Role role, std::shared_ptr<const Bundle> scripts)
        : mImpl(std::make_unique<Impl>(role, std::move(scripts)))
    {
    }

    Runtime::Runtime(Runtime& parent, std::shared_ptr<const Bundle> scripts)
        : mImpl(std::make_unique<Impl>(parent.mImpl->mRole, std::move(scripts), parent.mImpl.get()))
    {
    }

    Runtime::~Runtime()
    {
        if (mImpl->mState == Impl::State::Running)
            mImpl->mStopping.emit();
    }

    void Runtime::registerService(Role role, const char* name, const std::function<void(lua_State*)>& populate)
    {
        if (mImpl->mState != Impl::State::Configuring)
            throw std::logic_error("Cannot register a service after startup");
        if (role != mImpl->mRole)
            return;

        lua_State* lua = mImpl->mLua.get();
        StackGuard stack(lua);
        mImpl->mServices.push(lua);
        if (lua_getfield(lua, -1, name) != LUA_TNIL)
            throw std::logic_error(std::string("Duplicate Luau service: ") + name);
        lua_pop(lua, 1);
        lua_newtable(lua);
        const int index = lua_gettop(lua);
        populate(lua);
        if (lua_gettop(lua) != index || !lua_istable(lua, index))
            throw std::logic_error(std::string("Unbalanced Luau service registration: ") + name);
        finishTable(lua, name);
    }

    WorldBindings& Runtime::bindWorld(std::shared_ptr<World> world, std::string_view localPlayer)
    {
        if (!world->mRecords)
            world->mRecords = mImpl->mScripts->mRecords;
        mImpl->mWorld = std::make_unique<WorldBindings>(*this, std::move(world));
        mImpl->mWorld->registerServices(mImpl->mRole, localPlayer);
        return *mImpl->mWorld;
    }

    const Interaction* Runtime::localInteraction() const
    {
        if (!mImpl->mWorld || mImpl->mRole != Role::Client)
            return nullptr;
        const auto player = mImpl->mWorld->world().find(mImpl->mWorld->mLocalPlayer);
        return player && player->mState.mInteraction ? &*player->mState.mInteraction : nullptr;
    }

    WorldBindings* Runtime::worldBindings() const
    {
        return mImpl->mWorld.get();
    }

    void Runtime::copyGameRecords(lua_State* lua) const
    {
        if (mImpl->mWorld)
            mImpl->mWorld->registerGameRecords(lua, *mImpl->mScripts);
    }

    void Runtime::copyWorldServices(lua_State* lua) const
    {
        if (!mImpl->mWorld)
            return;
        mImpl->mServices.push(lua);
        for (const char* name : { "PlayerService", "WorldService", "InventoryService", "EquipmentService", "ItemService",
                 "InteractionService", "RecordService", "TimeService", "WeatherService", "CombatService",
                 "AnimationService", "ActivationService",
                 "ReplicationService", "PersistenceService", "ProjectileService", "OBScriptService",
                 "ReferenceService", "NavigationService", "ContactService", "ActorMovementService" })
        {
            lua_getfield(lua, -1, name);
            lua_setfield(lua, -3, name);
        }
        lua_pop(lua, 1);
    }

    RuntimeSignal& Runtime::createSignal()
    {
        return mImpl->mSignals.emplace_back();
    }

    RuntimeSignal& Runtime::stopping()
    {
        return mImpl->mStopping;
    }

    void Runtime::start()
    {
        mImpl->start();
    }

    void Runtime::startEntry(const Source& entry, const Bindings& bindings)
    {
        mImpl->startEntry(entry, bindings);
    }

    bool Runtime::busy() const
    {
        return lua_callbacks(mImpl->mLua.get())->instructionCountdown != 0;
    }

    void Runtime::withState(const std::function<void(lua_State*)>& function)
    {
        if (busy())
            throw std::logic_error("Cannot re-enter a running Luau VM");
        runProtected(mImpl->mLua.get(), function);
    }

    void Runtime::dispatchWorldEvents()
    {
        if (mImpl->mWorld)
            mImpl->mWorld->dispatch();
    }

    void Runtime::step(double seconds)
    {
        if (mImpl->mState != Impl::State::Running)
            throw std::logic_error("Cannot step an inactive Luau runtime");
        dispatchWorldEvents();
        mImpl->mStep.emit(seconds);
    }
}
