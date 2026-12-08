#ifndef OPENMW_SERVER_CONTENT_H
#define OPENMW_SERVER_CONTENT_H

#include <components/network/worldsession.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace ServerContent
{
    struct Config
    {
        std::vector<std::filesystem::path> mContent;
        std::string mCell;
        std::uint16_t mPort = 25565;
    };

    Config readConfig(const std::filesystem::path& path);
    Network::ContentFingerprint fingerprint(const std::vector<std::filesystem::path>& content);
    Network::WorldSession loadWorld(const Config& config);
}

#endif
