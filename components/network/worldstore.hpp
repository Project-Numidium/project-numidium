#ifndef NUMIDIUM_NETWORK_WORLDSTORE_H
#define NUMIDIUM_NETWORK_WORLDSTORE_H

#include "content.hpp"
#include "campaign.hpp"
#include "savecompatibility.hpp"

#include <components/persistence/store.hpp>
#include <components/sqlite3/db.hpp>

#include <filesystem>
#include <optional>
#include <string>

namespace Network
{
    struct WorldSave
    {
        std::filesystem::path mUserData;
        Content::Config mConfig;
        bool mInitializeCharacter = false;
        std::optional<PlayRequest> mRestore;
        std::optional<AccountId> mOwner;
    };

    struct WorldSummary
    {
        WorldId mId;
        std::string mName;
        std::string mCell;
        std::string mStatus;
        std::int64_t mLastPlayed;
        bool mPrivate;
        std::vector<std::string> mFiles;
        std::int64_t mCreated = 0;
        bool mHasCustomName = false;
    };

    struct ActiveWorldDatabase
    {
        WorldId mId;
        sqlite3& mDatabase;
    };

    std::vector<WorldSummary> listWorlds(const std::filesystem::path& userData,
        const std::vector<std::filesystem::path>& content, std::optional<ActiveWorldDatabase> active = {});

    // One writer per world. Private sessions edit a working copy until an explicit save.
    class WorldStore
    {
    public:
        WorldStore(const WorldSave& save, WorldSession& world, bool privateGame = false);

        void publishPrivateSave();
        void restoreState(WorldSession& world);
        void finishRestore();
        sqlite3& database() { return *mDatabase; }
        const std::string& name() const { return mName; }
        Persistence::Store data() & { return Persistence::Store(*mDatabase); }

        void saveRoster(const WorldSession& world, AccountId account);
        void savePlayer(const WorldSession& world, const ActivePlayer& player);
        void saveChanges(const WorldSession& world, bool checkpoint = false);
        void updateDoor(DoorState door);

    private:
        void create(const WorldSession& world, const Content::Config& config);
        WorldSession restore(const WorldSession& content, const Content::Config& config, std::int64_t& version);
        void migrate(const WorldSession& world, std::int64_t version);
        void insertRoster(const WorldSession& world, AccountId account);
        void replaceRoster(const WorldSession& world, AccountId account);
        DoorState readDoor(std::uint32_t expectedId) const;

        Sqlite3::Db mDatabase;
        Sqlite3::Db mOriginal;
        std::filesystem::path mPrivatePath;
        std::filesystem::path mBackupPath;
        std::optional<ContentMapping> mMapping;
        bool mBackedUp = false;
        std::string mName;
    };
}

#endif
