#include "worldstore.hpp"
#include "inventorysave.hpp"

#include <components/esmloader/worldcontent.hpp>
#include <components/files/conversion.hpp>
#include <chrono>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/conversion.hpp>
#include <components/persistence/database.hpp>
#include <components/persistence/query.hpp>
#include <components/sqlite3/transaction.hpp>

#include <algorithm>
#include <limits>
#include <tuple>
#include <utility>

namespace Network
{
    namespace
    {
        using Persistence::executeSql;
        using Persistence::Query;
        using Persistence::writeRow;

        constexpr char schema[] = R"(
            CREATE TABLE world (
                version INTEGER NOT NULL,
                id TEXT PRIMARY KEY NOT NULL,
                fingerprint TEXT NOT NULL,
                cell TEXT NOT NULL,
                game_id TEXT NOT NULL
            );
            CREATE TABLE content (
                load_order INTEGER PRIMARY KEY,
                filename TEXT UNIQUE NOT NULL
            );
            CREATE TABLE doors (
                id INTEGER PRIMARY KEY,
                revision INTEGER NOT NULL,
                opened INTEGER NOT NULL
            );
        )";

        constexpr char characterSchema[] = R"(
            CREATE TABLE characters (
                character TEXT PRIMARY KEY NOT NULL,
                account TEXT NOT NULL,
                slot INTEGER NOT NULL,
                name TEXT NOT NULL,
                x INTEGER NOT NULL,
                y INTEGER NOT NULL,
                z INTEGER NOT NULL,
                cell TEXT NOT NULL DEFAULT '',
                yaw REAL NOT NULL DEFAULT 0,
                pitch REAL NOT NULL DEFAULT 0,
                third_person INTEGER NOT NULL DEFAULT 0 CHECK (third_person IN (0, 1)),
                placed INTEGER NOT NULL CHECK (placed IN (0, 1)),
                UNIQUE(account, slot),
                UNIQUE(account, name)
            ) STRICT;
        )";

        std::string displayName(sqlite3& db, const std::string& cell, const WorldId& id, bool* custom = nullptr)
        {
            const std::string shortId = id.toString().substr(0, 8);
            std::string fallback = cell + " (" + shortId + ")";
            if (!validCharacterName(fallback))
                fallback = shortId;

            Sqlite3::Statement exists(db, Query{ "SELECT 1 FROM sqlite_master WHERE type='table' AND name='title'" });
            if (!Sqlite3::executeStep(db, exists))
                return fallback;

            Sqlite3::Statement title(db, Query{ "SELECT name FROM title" });
            std::string name;
            if (Sqlite3::executeStep(db, title))
                Sqlite3::getRow(db, *title.mHandle, name);
            if (!validCharacterName(name))
                return fallback;
            if (custom)
                *custom = true;
            return name;
        }

        void setName(sqlite3& db, const std::string& name)
        {
            executeSql(db, "CREATE TABLE IF NOT EXISTS title(name TEXT NOT NULL); DELETE FROM title;");
            writeRow(db, "INSERT INTO title VALUES (?)", name);
        }

        std::string digest(const WorldSession& world)
        {
            const auto fingerprint = world.saveFingerprint();
            return Misc::StringUtils::toHex({ reinterpret_cast<const char*>(fingerprint.data()), fingerprint.size() });
        }
    }

    std::vector<WorldSummary> listWorlds(const std::filesystem::path& userData,
        const std::vector<std::filesystem::path>& content, std::optional<ActiveWorldDatabase> active)
    {
        const auto root = userData / "multiplayer" / "worlds";
        std::vector<WorldSummary> result;
        if (!std::filesystem::is_directory(root))
            return result;

        std::vector<std::string> files;
        for (const auto& path : content)
            files.push_back(Content::logicalName(path));

        const auto gameId = Content::gameId(content);
        for (const auto& entry : std::filesystem::directory_iterator(root))
        {
            const auto id = WorldId::parse(entry.path().filename().string());
            const auto path = entry.path() / "world.sqlite3";
            if (!id || !std::filesystem::is_regular_file(path))
                continue;

            WorldSummary info{ *id, id->toString().substr(0, 8), {}, {}, 0,
                std::filesystem::is_regular_file(entry.path() / "singleplayer"), {} };
            bool identified = false;
            try
            {
                const auto modified = std::filesystem::last_write_time(path);
                info.mLastPlayed = std::chrono::duration_cast<std::chrono::seconds>(
                    (modified - std::chrono::file_clock::now()) + std::chrono::system_clock::now().time_since_epoch()).count();
                // A local solo session holds the world database open exclusively.
                Sqlite3::Db file;
                if (!active || active->mId != *id)
                    file = Sqlite3::makeDb(Files::pathToUnicodeString(path),
                        "PRAGMA trusted_schema=OFF; PRAGMA query_only=ON;");
                auto* db = file ? file.get() : &active->mDatabase;
                if (savedGameId(*db) != gameId)
                    continue;
                identified = true;
                Sqlite3::Statement world(*db, Query{ "SELECT version, id, cell FROM world" });
                if (!Sqlite3::executeStep(*db, world))
                    throw std::runtime_error("Missing world");
                std::string savedId;
                std::int64_t version;
                auto fields = std::tie(version, savedId, info.mCell);
                Sqlite3::getColumns(*db, *world.mHandle, fields);
                if (savedId != id->toString() || version < 1 || version > worldFormatVersion)
                    throw std::runtime_error("Invalid world");
                info.mCreated = createdTime(*db);
                info.mName = displayName(*db, info.mCell, info.mId, &info.mHasCustomName);
                info.mFiles = savedContentFiles(*db);
                if (files != info.mFiles)
                    info.mStatus = "ContentMismatch";
            }
            catch (const std::exception& error)
            {
                // Never expose a database in a game catalogue until its identity is known.
                if (!identified)
                    continue;
                info.mStatus = std::string_view(error.what()).find("locked") == std::string_view::npos
                    ? "Unreadable" : "Locked";
            }
            result.push_back(std::move(info));
        }
        std::ranges::sort(result, std::greater{}, &WorldSummary::mLastPlayed);
        return result;
    }

    void WorldStore::publishPrivateSave()
    {
        if (mPrivatePath.empty())
            throw std::logic_error("Expected a private world");
        if (!mOriginal)
        {
            auto staging = mPrivatePath;
            staging += ".pending";
            Persistence::backupDatabase(*mDatabase, staging);
            std::filesystem::rename(staging, mPrivatePath);
            mOriginal = Persistence::openDatabase(mPrivatePath);
        }
        else
        {
            if (!mBackedUp)
                Persistence::backupDatabase(*mOriginal, mPrivatePath.parent_path() / "previous.sqlite3");
            Persistence::copyDatabase(*mDatabase, *mOriginal);
        }
        mBackedUp = true;
    }

    WorldStore::WorldStore(const WorldSave& save, WorldSession& world, bool privateGame)
    {
        if (save.mUserData.empty() || save.mConfig.mContent.empty() || save.mConfig.mCell.empty()
            || !world.players().empty())
            throw std::invalid_argument("Open a multiplayer world before admitting players");

        if (!save.mConfig.mWorldName.empty() && !validCharacterName(save.mConfig.mWorldName))
            throw std::invalid_argument("Invalid world name");
        if (save.mConfig.mCopyPrivate && (privateGame || !save.mConfig.mWorldId || save.mConfig.mWorldName.empty()))
            throw std::invalid_argument("Choose a private world and a name for its copy");

        const auto id = save.mConfig.mWorldId.value_or(world.identity().mId);
        const auto directory = save.mUserData / "multiplayer" / "worlds" / id.toString();
        const auto path = directory / "world.sqlite3";
        if (save.mConfig.mWorldId)
        {
            if (!std::filesystem::is_regular_file(path))
                throw std::runtime_error("World does not exist: " + id.toString());
            const bool sourcePrivate = std::filesystem::is_regular_file(directory / "singleplayer");
            if (sourcePrivate != (privateGame || save.mConfig.mCopyPrivate))
                throw std::invalid_argument("Private worlds must be copied before hosting");
        }
        else if (privateGame ? std::filesystem::exists(directory) : !std::filesystem::create_directories(directory))
            throw std::runtime_error("Multiplayer world already exists: " + id.toString());

        if (privateGame)
        {
            mPrivatePath = path;
            mDatabase = Sqlite3::makeDb(":memory:", "PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON;");
            if (save.mConfig.mWorldId)
            {
                mOriginal = Persistence::openDatabase(path);
                checkGame(*mOriginal, Content::gameId(save.mConfig.mContent));
                if (!save.mRestore)
                    Persistence::copyDatabase(*mOriginal, *mDatabase);
            }
        }
        else
            mDatabase = Persistence::openDatabase(path);
        if (save.mRestore)
        {
            const auto& request = *save.mRestore;
            if (!privateGame || !save.mConfig.mWorldId || !save.mOwner || request.mWorld != id || !request.mSnapshot)
                throw std::invalid_argument("Invalid private snapshot request");
            auto source = readSave(snapshotPath(directory, *request.mSnapshot));
            checkSnapshot(*source, id, *save.mOwner, request.mCharacter, Content::gameId(save.mConfig.mContent));
            Persistence::copyDatabase(*source, *mDatabase);
            executeSql(*mDatabase, "DROP TABLE slot");
        }
        if (save.mConfig.mWorldId)
        {
            std::int64_t version;
            auto restored = restore(world, save.mConfig, version);
            if (version >= 3)
                data().validate();
            if (privateGame || save.mConfig.mCopyPrivate)
            {
                const auto& roster = restored.identity().mCharacters;
                if (roster.size() != 1 || roster.begin()->second.size() != 1
                    || (save.mOwner && roster.begin()->first != *save.mOwner))
                    throw std::runtime_error("Expected a private world with one character belonging to this account");
            }
            if (save.mConfig.mCopyPrivate)
            {
                // Validate the source first. Publish a new directory only after the cloned save is complete.
                auto copy = save.mConfig;
                copy.mWorldId = WorldId::generate();
                const auto target = directory.parent_path() / copy.mWorldId->toString();
                const auto staging = directory.parent_path() / (copy.mWorldId->toString() + ".pending");
                if (!std::filesystem::create_directory(staging))
                    throw std::runtime_error("Could not create world copy");
                Persistence::backupDatabase(*mDatabase, staging / "world.sqlite3");
                mDatabase = Persistence::openDatabase(staging / "world.sqlite3");
                {
                    Sqlite3::Transaction transaction(*mDatabase);
                    writeRow(*mDatabase, "UPDATE world SET id = ?", copy.mWorldId->toString());
                    setName(*mDatabase, copy.mWorldName);
                    // Private admission uses a placeholder until the player names their character in game.
                    if (version >= 3)
                    {
                        const auto owner = restored.identity().mCharacters.begin()->first;
                        const auto profiles = readCharacters(*mDatabase, owner);
                        if (profiles.size() == 1 && validCharacterName(profiles.front().mName))
                            writeRow(*mDatabase, "UPDATE characters SET name = ? WHERE character = ?",
                                profiles.front().mName, profiles.front().mId.toString());
                    }
                    transaction.commit();
                }
                restored = restore(world, copy, version);
                mDatabase.reset();
                std::filesystem::rename(staging, target);
                mDatabase = Persistence::openDatabase(target / "world.sqlite3");
            }
            else if (!privateGame && !mMapping)
                Persistence::backupDatabase(*mDatabase, directory / "previous.sqlite3");
            if (mMapping && !privateGame)
            {
                if (!save.mConfig.mCopyPrivate)
                    mBackupPath = directory / "previous.sqlite3";
                // Keep the exclusive writer lock, but do not publish a partial server migration.
                mOriginal = std::move(mDatabase);
                mDatabase = Sqlite3::makeDb(":memory:", "PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON;");
                Persistence::copyDatabase(*mOriginal, *mDatabase);
            }
            if (version < worldFormatVersion)
                migrate(restored, version);
            world = std::move(restored);
        }
        else
            create(world, save.mConfig);
        initializeMetadata(*mDatabase, save.mConfig.mWorldId ? 0 : saveTime());
        mName = displayName(*mDatabase, save.mConfig.mCell, world.identity().mId);
    }

    void WorldStore::restoreState(WorldSession& world)
    {
        restoreInventories(data(), world, mMapping ? &*mMapping : nullptr);
        if (!mMapping)
            return;

        // Rebuild all reference-bearing pages before stamping the new manifest. Private sessions
        // publish this working database only on save. Hosted sessions wait for script startup.
        Sqlite3::Transaction transaction(*mDatabase);
        writeSimulation(data(), world);
        writeInventories(data(), world);
        for (const auto& [account, characters] : world.identity().mCharacters)
            replaceRoster(world, account);
        executeSql(*mDatabase, "DELETE FROM doors; DELETE FROM content;");
        const auto door = world.door();
        if (door.mId)
            writeRow(*mDatabase, "INSERT INTO doors VALUES (?, ?, ?)", std::int64_t(door.mId),
                std::int64_t(door.mRevision), int(door.mOpen));
        int index = 0;
        for (const auto& file : mMapping->files())
            writeRow(*mDatabase, "INSERT INTO content VALUES (?, ?)", index++, file);
        writeRow(*mDatabase, "UPDATE world SET fingerprint = ?", digest(world));
        transaction.commit();
    }

    void WorldStore::finishRestore()
    {
        if (mMapping && mPrivatePath.empty())
        {
            if (!mBackupPath.empty())
                Persistence::backupDatabase(*mOriginal, mBackupPath);
            Persistence::copyDatabase(*mDatabase, *mOriginal);
            mDatabase = std::move(mOriginal);
        }
        mMapping.reset();
    }

    void WorldStore::create(const WorldSession& world, const Content::Config& config)
    {
        Sqlite3::Transaction transaction(*mDatabase);
        executeSql(*mDatabase, schema);
        executeSql(*mDatabase, characterSchema);
        data().createSchema();

        writeRow(*mDatabase, "INSERT INTO world VALUES (?, ?, ?, ?, ?)", worldFormatVersion,
            world.identity().mId.toString(), digest(world), config.mCell, Content::gameId(config.mContent));
        if (!config.mWorldName.empty())
            setName(*mDatabase, config.mWorldName);
        int index = 0;
        for (const auto& path : config.mContent)
            writeRow(*mDatabase, "INSERT INTO content VALUES (?, ?)", index++, Content::logicalName(path));

        const auto door = world.door();
        if (door.mId)
            writeRow(*mDatabase, "INSERT INTO doors VALUES (?, ?, ?)", std::int64_t(door.mId),
                std::int64_t(door.mRevision), int(door.mOpen));
        for (const auto& entry : world.identity().mCharacters)
            insertRoster(world, entry.first);
        transaction.commit();
    }

    WorldSession WorldStore::restore(
        const WorldSession& content, const Content::Config& config, std::int64_t& version)
    {
        sqlite3& db = *mDatabase;
        checkGame(db, Content::gameId(config.mContent));
        Sqlite3::Statement metadata(db, Query{ "SELECT version, id, fingerprint, cell FROM world" });
        if (!Sqlite3::executeStep(db, metadata))
            throw std::runtime_error("Missing multiplayer world metadata");

        std::string id, fingerprint, cell;
        auto fields = std::tie(version, id, fingerprint, cell);
        Sqlite3::getColumns(db, *metadata.mHandle, fields);
        if (Sqlite3::executeStep(db, metadata) || version < 1 || version > worldFormatVersion
            || id != config.mWorldId->toString())
            throw std::runtime_error("Invalid multiplayer world ID or unsupported save version");
        if (!Misc::StringUtils::ciEqual(cell, config.mCell))
            throw std::runtime_error("Saved world does not match the selected starting cell");

        std::vector<std::string> files;
        for (const auto& path : config.mContent)
            files.push_back(Content::logicalName(path));

        const auto saved = savedContentFiles(db);
        if (saved.empty())
            throw std::runtime_error("Missing saved content manifest");
        if (files != saved || fingerprint != digest(content))
        {
            if (content.worldContent() && content.worldContent()->mRequireExactContent)
                throw std::runtime_error("Saved world content does not match the active installation");
            const auto base = std::ranges::find_if(saved, [](const auto& name) {
                return name.ends_with(".esm") || name.ends_with(".ngame");
            });
            if (base != saved.end() && std::ranges::find(files, *base) == files.end())
                throw std::runtime_error("Missing required game file " + *base);
            mMapping.emplace(saved, std::move(files));
        }

        const DoorState state = content.door().mId ? readDoor(content.door().mId) : DoorState{};
        WorldIdentity identity{ *config.mWorldId, {}, {} };
        const char* sql = "SELECT account, character, slot, name, x, y, z, placed, cell, yaw, pitch, third_person "
                          "FROM characters ORDER BY account, slot";
        if (version == 1)
            sql = "SELECT account, character, 0, 'Player', 0, 0, 0, 1, '', 0.0, 0.0, 0 FROM characters";
        else if (version < 4)
            sql = "SELECT account, character, slot, name, x, y, 0, 1, '', 0.0, 0.0, 0 FROM characters ORDER BY account, slot";
        else if (version == 4)
            sql = "SELECT account, character, slot, name, x, y, z, placed, '', 0.0, 0.0, 0 FROM characters ORDER BY account, slot";
        else if (version == 5)
            sql = "SELECT account, character, slot, name, x, y, z, placed, cell, 0.0, 0.0, 0 FROM characters ORDER BY account, slot";
        Sqlite3::Statement roster(db, Query{ sql });
        while (Sqlite3::executeStep(db, roster))
        {
            std::string accountText, characterText, name, location;
            std::int64_t slot, x, y, z, placed, thirdPerson;
            float yaw, pitch;
            auto row = std::tie(accountText, characterText, slot, name, x, y, z, placed, location, yaw, pitch, thirdPerson);
            Sqlite3::getColumns(db, *roster.mHandle, row);
            const auto account = AccountId::parse(accountText);
            const auto character = CharacterId::parse(characterText);
            if (!account || !character || !std::in_range<std::int32_t>(x) || !std::in_range<std::int32_t>(y)
                || !std::in_range<std::int32_t>(z) || (placed != 0 && placed != 1) || (thirdPerson != 0 && thirdPerson != 1))
                throw std::runtime_error("Invalid multiplayer character");
            auto& list = identity.mCharacters[*account];
            if (list.size() >= maxCharacters || !std::cmp_equal(slot, list.size()))
                throw std::runtime_error("Invalid multiplayer character slot");
            list.push_back({ *character, std::move(name) });
            if (!location.empty())
            {
                const auto& start = content.worldContent() ? content.worldContent()->mCellName : config.mCell;
                if (Misc::StringUtils::ciEqual(location, "cell:" + start))
                    location = "cell:" + start;
                else
                {
                    const auto savedCell = content.worldContent() && location.starts_with("cell:")
                        ? content.worldContent()->resolveCell(location.substr(5)) : std::nullopt;
                    if (!savedCell && mMapping)
                        continue; // Keep the character but use the configured spawn if its cell disappeared.
                    if (!savedCell)
                        throw std::runtime_error("Saved character requires unavailable " + location);
                    location = "cell:" + *savedCell;
                }
            }
            // Prototype offsets relative to a test door are not cell coordinates.
            if (placed && (version >= 4 || !content.worldContent() || content.worldContent()->mGeometry.empty()))
                identity.mPositions.emplace(*character,
                    WorldPosition{ static_cast<std::int32_t>(x), static_cast<std::int32_t>(y),
                        static_cast<std::int32_t>(z), location, yaw, pitch, thirdPerson != 0 });
        }

        WorldSession restored(content.fingerprint(), state, std::move(identity), content.scripts(),
            content.saveFingerprint(), content.worldContent());
        restored.setExteriorRadius(config.mExteriorRadius);
        return restored;
    }

    DoorState WorldStore::readDoor(std::uint32_t expectedId) const
    {
        sqlite3& db = *mDatabase;
        Sqlite3::Statement doors(db, Query{ "SELECT id, revision, opened FROM doors" });
        if (!Sqlite3::executeStep(db, doors))
        {
            if (mMapping)
                return { expectedId };
            throw std::runtime_error("Missing saved door");
        }

        std::int64_t id, revision, opened;
        auto fields = std::tie(id, revision, opened);
        Sqlite3::getColumns(db, *doors.mHandle, fields);
        if (mMapping && std::in_range<std::uint32_t>(id))
        {
            if (mMapping->reference(static_cast<std::uint32_t>(id)) != expectedId)
                return { expectedId };
            id = expectedId;
        }
        if (Sqlite3::executeStep(db, doors) || id != expectedId || revision < 0
            || revision > std::numeric_limits<std::uint32_t>::max() || opened != revision % 2)
            throw std::runtime_error("Invalid saved door state");
        return { expectedId, static_cast<std::uint32_t>(revision), opened != 0 };
    }

    void WorldStore::migrate(const WorldSession& world, std::int64_t version)
    {
        Sqlite3::Transaction transaction(*mDatabase);
        if (version < 6)
        {
            executeSql(*mDatabase, "DROP TABLE characters");
            executeSql(*mDatabase, characterSchema);
            for (const auto& entry : world.identity().mCharacters)
                insertRoster(world, entry.first);
        }
        if (version < 3)
            data().createSchema();

        const auto gameId = savedGameId(*mDatabase);
        Sqlite3::Statement column(
            *mDatabase, Query{ "SELECT 1 FROM pragma_table_info('world') WHERE name = 'game_id'" });
        if (!Sqlite3::executeStep(*mDatabase, column))
            executeSql(*mDatabase, "ALTER TABLE world ADD COLUMN game_id TEXT NOT NULL DEFAULT ''");
        writeRow(*mDatabase, "UPDATE world SET version = ?, game_id = ?", worldFormatVersion, gameId);
        transaction.commit();
    }

    void WorldStore::insertRoster(const WorldSession& world, AccountId account)
    {
        int slot = 0;
        for (const auto& character : world.characters(account))
        {
            const auto& positions = world.identity().mPositions;
            const auto it = positions.find(character.mId);
            const auto position = it == positions.end() ? WorldPosition{} : it->second;
            writeRow(*mDatabase,
                "INSERT INTO characters (character, account, slot, name, x, y, z, placed, cell, yaw, pitch, third_person) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                character.mId.toString(), account.toString(), slot++, character.mName, position.mX, position.mY,
                position.mZ, int(it != positions.end()), position.mCell, position.mYaw, position.mPitch, int(position.mThirdPerson));
        }
    }

    void WorldStore::replaceRoster(const WorldSession& world, AccountId account)
    {
        Sqlite3::Statement remove(*mDatabase, Query{ "DELETE FROM characters WHERE account = ?" });
        Sqlite3::execute(*mDatabase, remove, account.toString());
        insertRoster(world, account);
    }

    void WorldStore::saveRoster(const WorldSession& world, AccountId account)
    {
        Sqlite3::Transaction transaction(*mDatabase);
        replaceRoster(world, account);
        transaction.commit();
    }

    void WorldStore::savePlayer(const WorldSession& world, const ActivePlayer& player)
    {
        Sqlite3::Transaction transaction(*mDatabase);
        replaceRoster(world, player.mAccount);
        writePlayer(data(), world, player);
        transaction.commit();
    }

    void WorldStore::saveChanges(const WorldSession& world, bool checkpoint)
    {
        const bool inventory = checkpoint || world.graph()->mInventoryDirty;
        const bool simulation = checkpoint || world.graph()->mSimulationDirty;
        if (!inventory && !simulation && world.changedPositions().empty())
            return;

        // A paid trip and its fare must survive a restart together.
        Sqlite3::Transaction transaction(*mDatabase);
        if (checkpoint)
        {
            // Replication consumes changedPositions long before the next checkpoint.
            for (const auto& [account, roster] : world.identity().mCharacters)
                replaceRoster(world, account);
            if (world.door().mId)
                updateDoor(world.door());
        }
        if (inventory)
            writeInventories(data(), world);
        if (simulation)
            writeSimulation(data(), world);

        // Movement can follow a portal crossing in the same tick. The roster retains the
        // final position even if sending the activation result disconnected the player.
        for (const CharacterId& character : world.changedPositions())
        {
            const auto& position = world.identity().mPositions.at(character);
            writeRow(*mDatabase, "UPDATE characters SET x = ?, y = ?, z = ?, placed = 1, cell = ?, "
                "yaw = ?, pitch = ?, third_person = ? WHERE character = ?",
                position.mX, position.mY, position.mZ, position.mCell, position.mYaw, position.mPitch,
                int(position.mThirdPerson), character.toString());
        }
        transaction.commit();
    }

    void WorldStore::updateDoor(DoorState door)
    {
        writeRow(*mDatabase, "UPDATE doors SET revision = ?, opened = ? WHERE id = ?", std::int64_t(door.mRevision),
            int(door.mOpen), std::int64_t(door.mId));
    }
}
