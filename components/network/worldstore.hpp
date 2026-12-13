#ifndef OPENMW_NETWORK_WORLDSTORE_H
#define OPENMW_NETWORK_WORLDSTORE_H

#include "content.hpp"

#include <components/sqlite3/db.hpp>

#include <filesystem>
#include <string>

namespace Network
{
    struct WorldSave
    {
        std::filesystem::path mUserData;
        Content::Config mConfig;
    };

    // One writer per world. Commit each permanent change before announcing it to clients.
    class WorldStore
    {
    public:
        WorldStore(const WorldSave& save, WorldSession& world);

        void saveRoster(const WorldSession& world, AccountId account);
        void savePositions(const WorldSession& world, std::span<const ActorState> updates);
        void updateDoor(DoorState door);

    private:
        void create(const WorldSession& world, const Content::Config& config);
        WorldSession restore(const WorldSession& content, const Content::Config& config, std::int64_t& version) const;
        void migrateRoster(const WorldSession& world);
        void insertRoster(const WorldSession& world, AccountId account);
        DoorState readDoor(std::uint32_t expectedId) const;
        void backup(const std::filesystem::path& path) const;

        Sqlite3::Db mDatabase;
    };
}

#endif
