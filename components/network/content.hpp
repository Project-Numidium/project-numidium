#ifndef OPENMW_NETWORK_CONTENT_H
#define OPENMW_NETWORK_CONTENT_H

#include <components/network/worldsession.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace Network::Content
{
    struct Config
    {
        std::vector<std::filesystem::path> mContent;
        std::string mCell;
        std::uint16_t mPort = 25565;
        std::optional<WorldId> mWorldId = {};
    };

    struct Manifest
    {
        ContentFingerprint mFingerprint;
        std::shared_ptr<const Scripting::Bundle> mScripts;
    };

    Manifest prepare(const std::vector<std::filesystem::path>& content);
    std::string logicalName(const std::filesystem::path& path);
    Config readConfig(const std::filesystem::path& path);
    Network::ContentFingerprint fingerprint(const std::vector<std::filesystem::path>& content);
    Network::WorldSession loadWorld(const Config& config);
}

#endif
