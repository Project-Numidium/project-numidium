#ifndef OPENMW_NETWORK_SCRIPTING_BUNDLE_H
#define OPENMW_NETWORK_SCRIPTING_BUNDLE_H

#include <components/lua/multiplayerscript.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace Network::Scripting
{
    struct Source
    {
        LuaUtil::MultiplayerScript mRole;
        std::string mPath;
        std::string mText;
    };

    // Execute exactly the local sources covered by the handshake fingerprint.
    struct Bundle
    {
        std::vector<std::string> mContentNames;
        std::vector<Source> mSources;
    };

    std::string readSource(const std::filesystem::path& path);
    void addDeclarations(Bundle& bundle, const std::filesystem::path& manifest, std::string_view text);
}

#endif
