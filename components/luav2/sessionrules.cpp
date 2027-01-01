#include "sessionrules.hpp"

#include "bundle.hpp"
#include "recordcatalog.hpp"
#include "runtime.hpp"

#include <stdexcept>

#include <components/lua/binding.hpp>
#include <components/files/fixedpath.hpp>
#include <fstream>
#include <sstream>

namespace LuaV2
{
    namespace
    {
        // Preparation executes before any mod VFS is active. Read only the installation's
        // policy directory, never a network path, plugin override or save-provided script.
        std::map<ESM::GameFormat, SessionRules> loadRegistry()
        {
            const Files::FixedPath paths("numidium");
            const auto base = std::filesystem::path("resources/vfs/scripts/numidium-v2");
            auto directory = paths.getLocalPath() / base;
            if (!std::filesystem::exists(directory / "session_registry.lua"))
                directory = paths.getGlobalDataPath() / base;
            const auto read = [&](const std::string& name) {
                const std::filesystem::path path(name);
                if (path.has_root_path() || name.find("..") != name.npos || path.extension() != ".lua")
                    throw std::invalid_argument("Invalid session module " + name);
                std::ifstream input(directory / path);
                if (!input)
                    throw std::runtime_error("Missing installed session module " + name);
                return std::string(std::istreambuf_iterator<char>(input), {});
            };
            std::map<ESM::GameFormat, SessionRules> result;
            Runtime runtime(Role::Server, std::make_shared<Bundle>());
            runtime.withState([&](lua_State* lua) {
                using namespace LuaUtil::Binding;
                loadText(lua, read("session_registry.lua"), "session_registry.lua");
                call(lua, 0, 1);
                lua_pushnil(lua);
                while (lua_next(lua, -2))
                {
                    ESM::GameFormat format{};
                    std::istringstream stream{ std::string(checkString(lua, -2)) };
                    if (!(stream >> format) || !lua_istable(lua, -1) || result.contains(format))
                        throw std::runtime_error("Invalid session registration");
                    auto& rules = result[format];
                    if (lua_rawgetfield(lua, -1, "ScriptRuntime") != LUA_TNIL)
                    {
                        if (checkString(lua, -1) != "OBScript")
                            throw std::invalid_argument("Unknown session script runtime");
                        rules.mUseOBScript = true;
                    }
                    lua_pop(lua, 1);
                    const auto module = [&](const char* key, std::string* entry = nullptr) {
                        lua_rawgetfield(lua, -1, key);
                        std::string source;
                        if (lua_istable(lua, -1))
                        {
                            const int count = lua_objlen(lua, -1);
                            if (count % 2 == 0)
                                throw std::runtime_error("Expected module dependencies followed by an entry");
                            const auto at = [&](int i) {
                                lua_rawgeti(lua, -1, i);
                                std::string value(checkString(lua, -1));
                                lua_pop(lua, 1);
                                return value;
                            };
                            for (int i = 1; i < count; i += 2)
                                source += "local " + at(i) + " = (function()\n" + read(at(i+1)) + "\nend)()\n";
                            const auto path = at(count);
                            if (entry)
                                *entry = path;
                            source += read(path);
                        }
                        lua_pop(lua, 1);
                        return source;
                    };
                    rules.mSource = module("Session", &rules.mPath);
                    rules.mScenario = module("Simulation");
                    rules.mObjectViews = module("ObjectViews");
                    if (lua_rawgetfield(lua, -1, "ObjectNamespace") != LUA_TNIL)
                        rules.mObjectNamespace = checkString(lua, -1);
                    lua_pop(lua, 1);
                    rules.mActorModels = module("Actors");
                    rules.mInventory = module("Inventory");
                    if (rules.mSource.empty())
                        throw std::runtime_error("Missing session entry point");
                    lua_pop(lua, 1);
                }
                lua_pop(lua, 1);
            });
            return result;
        }
    }

    const SessionRules* sessionRulesFor(ESM::GameFormat format)
    {
        if (format == ESM::GameFormat::TES3 || format == ESM::GameFormat::Unknown)
            return nullptr;
        static const auto policies = loadRegistry();
        const auto it = policies.find(format);
        return it == policies.end() ? nullptr : &it->second;
    }

    const SessionRules* sessionRules(const std::shared_ptr<const RecordCatalog>& records)
    {
        return records ? records->sessionRules() : nullptr;
    }

    std::map<std::string, Mechanism> SessionRules::mechanisms() const
    {
        std::map<std::string, Mechanism> result;
        Runtime runtime(Role::Server, std::make_shared<Bundle>());
        runtime.withState([&](lua_State* lua) {
            using namespace LuaUtil::Binding;
            pushFunction(lua, "Mechanisms");
            call(lua, 0, 1);
            if (!lua_istable(lua, -1))
                throw std::invalid_argument("Expected mechanism definitions");
            lua_pushnil(lua);
            while (lua_next(lua, -2))
            {
                const std::string key(checkString(lua, -2));
                if (!lua_istable(lua, -1))
                    throw std::invalid_argument("Invalid mechanism " + key);
                auto& entry = result[key];
                lua_rawgetfield(lua, -1, "Sequence");
                entry.mSequence = checkString(lua, -1);
                lua_pop(lua, 1);
                if (key == "Door" || key == "Activator")
                {
                    lua_rawgetfield(lua, -1, "ReverseSequence");
                    entry.mReverseSequence = checkString(lua, -1);
                    lua_pop(lua, 2);
                    continue;
                }
                lua_rawgetfield(lua, -1, "Seconds");
                entry.mSeconds = static_cast<float>(checkNumber(lua, -1));
                if (!(entry.mSeconds > 0 && entry.mSeconds <= 60))
                    throw std::invalid_argument("Invalid mechanism duration");
                lua_pop(lua, 1);
                lua_rawgetfield(lua, -1, "Linked");
                if (!lua_isnil(lua, -1))
                    entry.mLinked = checkString(lua, -1);
                lua_pop(lua, 2);
            }
        });
        return result;
    }

    void SessionRules::pushFunction(lua_State* lua, const char* name) const
    {
        LuaUtil::Binding::loadText(lua, mSource, mPath.c_str());
        LuaUtil::Binding::call(lua, 0, 1);
        lua_getfield(lua, -1, name);
        lua_remove(lua, -2);
        if (!lua_isfunction(lua, -1))
            throw std::runtime_error(std::string(mPath) + " is missing " + name);
    }
}
