#ifndef NUMIDIUM_NETWORK_CONTENT_H
#define NUMIDIUM_NETWORK_CONTENT_H

#include <components/network/worldsession.hpp>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace VFS
{
    class Manager;
}

namespace Network::Content
{
    enum class LoadStage : std::uint16_t
    {
        Content,
        Records,
        Cells,
        Collision,
        World,
        Player,
    };

    struct LoadStatus
    {
        LoadStage mStage = LoadStage::Content;
        std::uint16_t mFile = 0;
        float mFileProgress = 0;
    };

    using LoadProgress = std::function<void(LoadStatus)>;

    struct Config
    {
        std::vector<std::filesystem::path> mContent;
        std::string mCell;
        std::uint16_t mPort = 25565;
        std::optional<WorldId> mWorldId = {};
        std::vector<std::filesystem::path> mData{};
        std::vector<std::string> mArchives{};
        std::vector<std::string> mAdditionalCells{};
        unsigned mExteriorRadius = 1;
        std::string mBindAddress = "127.0.0.1";
        std::string mWorldName;
        bool mCopyPrivate = false;
        bool mNormaliseRaceSpeed = false;
        bool mTrainBaseSkills = false;
        std::string mFallbackCell;
    };

    struct Manifest
    {
        ContentFingerprint mFingerprint;
        std::shared_ptr<const LuaV2::Bundle> mScripts;
    };

    void preparePlayerStart(EsmLoader::WorldContent& world, const Manifest& manifest);
    Manifest prepare(const std::vector<std::filesystem::path>& content);
    std::string gameId(const std::vector<std::filesystem::path>& content);
    std::string logicalName(const std::filesystem::path& path);
    Config readConfig(const std::filesystem::path& path);
    Network::ContentFingerprint fingerprint(const std::vector<std::filesystem::path>& content);
    Network::WorldSession loadWorld(
        const Config& config, const VFS::Manager* vfs = nullptr, const LoadProgress& progress = {});
}

#endif
