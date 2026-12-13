#include "runtime.hpp"

#include "bundle.hpp"
#include "call.hpp"
#include "signal.hpp"

#include <components/debug/debuglog.hpp>
#include <components/lua/luastateptr.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <algorithm>
#include <map>

namespace Network::Scripting
{
    using namespace LuaUtil::Binding;
    using LuaUtil::MultiplayerScript;

    namespace
    {
        void instructionLimit(lua_State* lua)
        {
            // Keep the limit in force if a script tries to catch it with pcall.
            lua_callbacks(lua)->instructionCountdown = 1;
            luaL_error(lua, "Multiplayer Luau instruction limit exceeded");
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
        Impl(std::shared_ptr<const Bundle> scripts, WorldId world, std::optional<CharacterId> character)
            : mScripts(std::move(scripts))
            , mLua(luaL_newstate())
        {
            if (!mLua)
                throw std::runtime_error("Could not create multiplayer Luau VM");

            lua_State* lua = mLua.get();
            auto* callbacks = lua_callbacks(lua);
            callbacks->userdata = this;
            callbacks->instruction = instructionLimit;
            callbacks->allowAllocation = allowAllocation;

            luaL_openlibs(lua);
            for (const char* name : { "os", "debug", "getfenv", "setfenv", "newproxy" })
            {
                lua_pushnil(lua);
                lua_setglobal(lua, name);
            }
            lua_pushstring(lua, character ? "Client" : "Server");
            pushFunction<print>(lua, 1);
            lua_setglobal(lua, "print");
            pushFunction<requireModule>(lua);
            lua_setglobal(lua, "require");
            registerBindings(lua, world, character);
            luaL_sandbox(lua);

            const auto role = character ? MultiplayerScript::Client : MultiplayerScript::Server;
            for (const auto& source : mScripts->mSources)
            {
                if (source.mRole != role)
                    continue;
                try
                {
                    runProtected(lua, [&](lua_State* state) {
                        loadText(state, source.mText, source.mPath.c_str());
                        call(state, 0, 0);
                    });
                }
                catch (const std::exception& e)
                {
                    throw std::runtime_error(
                        std::string(character ? "CLIENT " : "SERVER ") + source.mPath + ": " + e.what());
                }
            }
        }

        void registerBindings(lua_State* lua, WorldId world, std::optional<CharacterId> character)
        {
            lua_newtable(lua); // OpenMW
            lua_newtable(lua); // Services

            lua_newtable(lua);
            lua_pushstring(lua, character ? "Client" : "Server");
            lua_setfield(lua, -2, "Role");
            pushString(lua, world.toString());
            lua_setfield(lua, -2, "WorldId");
            if (character)
            {
                pushString(lua, character->toString());
                lua_setfield(lua, -2, "CharacterId");
            }
            else
            {
                mJoined.push(lua);
                lua_setfield(lua, -2, "PlayerJoined");
                mLeft.push(lua);
                lua_setfield(lua, -2, "PlayerLeft");
            }
            mStopping.push(lua);
            lua_setfield(lua, -2, "Stopping");
            finishTable(lua, "MultiplayerService");

            lua_newtable(lua);
            setFunction<hasFile>(lua, "HasFile");
            finishTable(lua, "ContentService");

            lua_newtable(lua);
            mStep.push(lua);
            lua_setfield(lua, -2, character ? "PreRender" : "Heartbeat");
            finishTable(lua, "RunService");
            finishTable(lua, "Services");

            if (character)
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
            lua_setglobal(lua, "OpenMW");
        }

        static Impl& runtime(lua_State* lua) { return *static_cast<Impl*>(lua_callbacks(lua)->userdata); }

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
                throw std::invalid_argument("Expected a multiplayer module name");
            std::string path(name);
            std::ranges::replace(path, '.', '/');
            path += ".lua";
            const auto& sources = self.mScripts->mSources;
            const auto module = std::ranges::find(sources, path, &Source::mPath);
            if (module == sources.end() || module->mRole != MultiplayerScript::Shared)
                throw std::runtime_error("Expected a declared SHARED module: " + path);

            auto [entry, added] = self.mModules.try_emplace(path);
            if (!added)
            {
                if (!entry->second)
                    throw std::runtime_error("Circular multiplayer require: " + path);
                entry->second.push(lua);
                return 1;
            }

            try
            {
                loadText(lua, module->mText, module->mPath.c_str());
                call(lua, 0, 1);
                if (lua_isnil(lua, -1))
                    throw std::runtime_error("SHARED module must return a value: " + path);
                entry->second = RegistryRef(lua, -1);
                return 1;
            }
            catch (...)
            {
                self.mModules.erase(entry);
                throw;
            }
        }

        std::shared_ptr<const Bundle> mScripts;
        // Release every registry reference before closing the VM.
        LuaUtil::LuaStatePtr mLua;
        std::map<std::string, RegistryRef> mModules;
        Signal mStep;
        Signal mJoined;
        Signal mLeft;
        Signal mStopping;
    };

    Runtime::Runtime(std::shared_ptr<const Bundle> scripts, WorldId world, std::optional<CharacterId> localCharacter)
    {
        const auto role = localCharacter ? MultiplayerScript::Client : MultiplayerScript::Server;
        if (scripts && std::ranges::find(scripts->mSources, role, &Source::mRole) != scripts->mSources.end())
            mImpl = std::make_unique<Impl>(std::move(scripts), world, localCharacter);
    }

    Runtime::~Runtime()
    {
        if (mImpl)
            mImpl->mStopping.emit(mImpl->mLua.get());
    }

    void Runtime::step(double seconds)
    {
        if (mImpl)
            mImpl->mStep.emit(mImpl->mLua.get(), seconds);
    }

    void Runtime::playerJoined(CharacterId character)
    {
        if (mImpl)
            mImpl->mJoined.emit(mImpl->mLua.get(), std::string_view(character.toString()));
    }

    void Runtime::playerLeft(CharacterId character)
    {
        if (mImpl)
            mImpl->mLeft.emit(mImpl->mLua.get(), std::string_view(character.toString()));
    }
}
