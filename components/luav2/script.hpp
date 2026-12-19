#ifndef NUMIDIUM_COMPONENTS_LUAV2_SCRIPT_H
#define NUMIDIUM_COMPONENTS_LUAV2_SCRIPT_H

#include <optional>
#include <stdexcept>
#include <string_view>

namespace LuaV2
{
    enum class Role
    {
        Client,
        Server
    };

    enum class ScriptKind
    {
        Client,
        Server,
        ClientModule,
        ServerModule,
        Shared
    };

    constexpr bool isEntry(ScriptKind kind, Role role)
    {
        return kind == (role == Role::Client ? ScriptKind::Client : ScriptKind::Server);
    }

    constexpr bool isModule(ScriptKind kind, Role role)
    {
        return kind == ScriptKind::Shared
            || kind == (role == Role::Client ? ScriptKind::ClientModule : ScriptKind::ServerModule);
    }

    // Both manifest readers must agree on which declarations have no legacy script ID.
    inline std::optional<ScriptKind> parseScriptKind(std::string_view tag, std::string_view path)
    {
        tag = tag.substr(0, tag.find_last_not_of(" \t") + 1);
        ScriptKind kind;
        if (tag == "CLIENT")
            kind = ScriptKind::Client;
        else if (tag == "SERVER")
            kind = ScriptKind::Server;
        else if (tag == "CLIENT_MODULE")
            kind = ScriptKind::ClientModule;
        else if (tag == "SERVER_MODULE")
            kind = ScriptKind::ServerModule;
        else if (tag == "SHARED")
            kind = ScriptKind::Shared;
        else
            return {};

        if (kind == ScriptKind::Client || kind == ScriptKind::Server)
        {
            if (!path.ends_with(".v2.lua"))
                throw std::invalid_argument("SERVER and CLIENT require a .v2.lua entry point");
        }
        else if (!path.ends_with(".lua") || path.ends_with(".v2.lua"))
            throw std::invalid_argument("Modules require a .lua path without the .v2 suffix");
        return kind;
    }
}

#endif
