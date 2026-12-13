#ifndef OPENMW_COMPONENTS_LUA_MULTIPLAYERSCRIPT_H
#define OPENMW_COMPONENTS_LUA_MULTIPLAYERSCRIPT_H

#include <optional>
#include <stdexcept>
#include <string_view>

namespace LuaUtil
{
    enum class MultiplayerScript
    {
        Server,
        Client,
        Shared
    };

    // Multiplayer declarations never enter the single-player script configuration or its save IDs.
    inline std::optional<MultiplayerScript> multiplayerScript(std::string_view tag, std::string_view path)
    {
        tag = tag.substr(0, tag.find_last_not_of(" \t") + 1);
        MultiplayerScript role;
        if (tag == "SERVER")
            role = MultiplayerScript::Server;
        else if (tag == "CLIENT")
            role = MultiplayerScript::Client;
        else if (tag == "SHARED")
            role = MultiplayerScript::Shared;
        else
            return {};

        if (role == MultiplayerScript::Shared)
        {
            if (!path.ends_with(".lua") || path.ends_with(".v2.lua"))
                throw std::invalid_argument("SHARED expects a .lua module");
        }
        else if (!path.ends_with(".v2.lua"))
            throw std::invalid_argument("SERVER and CLIENT require a .v2.lua entry point");
        return role;
    }
}

#endif
