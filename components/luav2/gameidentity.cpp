#include "gameidentity.hpp"

#include "bundle.hpp"
#include "runtime.hpp"

#include <components/lua/binding.hpp>
#include <components/misc/strings/lower.hpp>
#include <luav2/gameidentitydata.hpp>

#include <map>
#include <stdexcept>

namespace LuaV2
{
    namespace
    {
        // Read the trusted registry once. Save browsing must never run scripts from
        // the installation being inspected or require an application CLIENT.
        std::map<std::string, std::string> loadRegistry()
        {
            std::map<std::string, std::string> result;
            Runtime runtime(Role::Server, std::make_shared<Bundle>());
            runtime.withState([&](lua_State* lua) {
                using namespace LuaUtil::Binding;
                loadText(lua, sGameIdentity, "game_identity.lua");
                call(lua, 0, 1);
                lua_pushnil(lua);
                while (lua_next(lua, -2))
                {
                    const auto file = Misc::StringUtils::lowerCase(checkString(lua, -2));
                    const auto id = checkString(lua, -1);
                    if (file.empty() || id.empty() || id.size() > 64
                        || id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string_view::npos
                        || !result.emplace(file, id).second)
                        throw std::runtime_error("Invalid game identity registration");
                    lua_pop(lua, 1);
                }
            });
            return result;
        }
    }

    std::string gameId(std::span<const std::string> files)
    {
        static const auto registry = loadRegistry();
        std::string registered;
        std::string master;
        std::string first;
        for (const auto& file : files)
        {
            const auto name = Misc::StringUtils::lowerCase(file);
            if (const auto entry = registry.find(name); entry != registry.end())
            {
                if (!registered.empty() && registered != entry->second)
                    throw std::runtime_error("Content contains multiple game identities");
                registered = entry->second;
            }
            if (master.empty() && (name.ends_with(".esm") || name.ends_with(".ngame")))
                master = name;
            if (first.empty() && !name.ends_with(".nscripts"))
                first = name;
        }
        if (!registered.empty())
            return registered;
        // Unregistered standalones keep their own namespace. Never infer a known
        // game from a file format, a starting cell or the currently running game.
        if (!master.empty())
            return "master:" + master;
        if (first.empty() && !files.empty())
            first = Misc::StringUtils::lowerCase(files.front());
        return first.empty() ? std::string{} : "file:" + first;
    }
}
