#ifndef NUMIDIUM_NETWORK_CAMPAIGN_H
#define NUMIDIUM_NETWORK_CAMPAIGN_H

#include "identity.hpp"

#include <components/sqlite3/db.hpp>

#include <vector>

namespace Network
{
    struct PlayRequest
    {
        WorldId mWorld;
        std::optional<CharacterId> mCharacter;
        std::string mNewName;
        std::optional<SnapshotId> mSnapshot;
        // A snapshot normally supplies only world state. Rolling back the character requires explicit consent.
        bool mRestoreCharacter = false;
    };

    struct CharacterSummary
    {
        CharacterId mId;
        std::string mName;
        std::string mCell;
        std::string mClass;
        double mLevel = 1;
        double mHealth = 0;
        double mMaxHealth = 0;
        double mPlayed = 0;
        std::int64_t mTime = 0;
        bool mScreenshot = false;
    };

    struct Snapshot
    {
        SnapshotId mId;
        std::string mDescription;
        std::string mKind;
        CharacterSummary mProfile;
    };

    std::filesystem::path snapshotPath(const std::filesystem::path& directory, SnapshotId id);
    std::vector<Snapshot> snapshots(
        const std::filesystem::path& directory, WorldId world, AccountId account, CharacterId character);
    void checkSnapshot(sqlite3& db, WorldId world, AccountId account, CharacterId character);
    SnapshotId createSnapshot(sqlite3& db, const std::filesystem::path& directory, AccountId account,
        CharacterId character, std::string_view name, std::string_view kind, std::optional<SnapshotId> overwrite,
        int limit);
    std::int64_t saveTime();
    std::int64_t createdTime(sqlite3& db);
    void initializeMetadata(sqlite3& db, std::int64_t created);
    std::vector<CharacterSummary> readCharacters(sqlite3& db, AccountId account);
    void savePreview(sqlite3& db, CharacterId character, const std::vector<char>& jpeg, double health, double played);
    std::vector<char> readPreview(sqlite3& db, CharacterId character);
    Sqlite3::Db readSave(const std::filesystem::path& file);
}

#endif
