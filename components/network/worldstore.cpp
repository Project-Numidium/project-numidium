#include "worldstore.hpp"

#include <components/files/conversion.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/conversion.hpp>
#include <components/sqlite3/request.hpp>
#include <components/sqlite3/transaction.hpp>

#include <limits>
#include <tuple>
#include <utility>

namespace Network
{
    namespace
    {
        constexpr int formatVersion = 2;

        constexpr char schema[] = R"(
            CREATE TABLE world (
                version INTEGER NOT NULL,
                id TEXT PRIMARY KEY NOT NULL,
                fingerprint TEXT NOT NULL,
                cell TEXT NOT NULL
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
                UNIQUE(account, slot),
                UNIQUE(account, name)
            ) STRICT;
        )";

        void executeSql(sqlite3& db, const char* sql)
        {
            if (sqlite3_exec(&db, sql, nullptr, nullptr, nullptr) != SQLITE_OK)
                throw std::runtime_error(sqlite3_errmsg(&db));
        }

        struct Query
        {
            std::string_view mSql;
            std::string_view text() const { return mSql; }

            void bind(sqlite3& db, sqlite3_stmt& statement, const auto&... values) const
            {
                int index = 1;
                (Sqlite3::bindParameter(db, statement, index++, values), ...);
            }
        };

        void writeRow(sqlite3& db, std::string_view sql, const auto&... values)
        {
            Sqlite3::Statement statement(db, Query{ sql });
            if (Sqlite3::execute(db, statement, values...) != 1)
                throw std::runtime_error("Could not update multiplayer world");
        }

        std::string digest(const WorldSession& world)
        {
            const auto fingerprint = world.fingerprint();
            return Misc::StringUtils::toHex({ reinterpret_cast<const char*>(fingerprint.data()), fingerprint.size() });
        }
    }

    WorldStore::WorldStore(const WorldSave& save, WorldSession& world)
    {
        if (save.mUserData.empty() || save.mConfig.mContent.empty() || save.mConfig.mCell.empty()
            || !world.players().empty())
            throw std::invalid_argument("Open a multiplayer world before admitting players");

        const auto id = save.mConfig.mWorldId.value_or(world.identity().mId);
        const auto directory = save.mUserData / "multiplayer" / "worlds" / id.toString();
        const auto path = directory / "world.sqlite3";
        if (save.mConfig.mWorldId)
        {
            if (!std::filesystem::is_regular_file(path))
                throw std::runtime_error("Multiplayer world does not exist: " + id.toString());
        }
        else if (!std::filesystem::create_directories(directory))
            throw std::runtime_error("Multiplayer world already exists: " + id.toString());

        // Hold the write lock between commits so two hosts cannot simulate the same save.
        mDatabase = Sqlite3::makeDb(Files::pathToUnicodeString(path),
            "PRAGMA trusted_schema=OFF; PRAGMA locking_mode=EXCLUSIVE; PRAGMA synchronous=FULL; BEGIN EXCLUSIVE; "
            "COMMIT;");
        if (save.mConfig.mWorldId)
        {
            std::int64_t version;
            auto restored = restore(world, save.mConfig, version);
            backup(directory / "previous.sqlite3");
            if (version == 1)
                migrateRoster(restored);
            world = std::move(restored);
        }
        else
            create(world, save.mConfig);
    }

    void WorldStore::create(const WorldSession& world, const Content::Config& config)
    {
        Sqlite3::Transaction transaction(*mDatabase);
        executeSql(*mDatabase, schema);
        executeSql(*mDatabase, characterSchema);

        writeRow(*mDatabase, "INSERT INTO world VALUES (?, ?, ?, ?)", formatVersion, world.identity().mId.toString(),
            digest(world), config.mCell);
        int index = 0;
        for (const auto& path : config.mContent)
            writeRow(*mDatabase, "INSERT INTO content VALUES (?, ?)", index++, Content::logicalName(path));

        const auto door = world.door();
        writeRow(*mDatabase, "INSERT INTO doors VALUES (?, ?, ?)", std::int64_t(door.mId), std::int64_t(door.mRevision),
            int(door.mOpen));
        for (const auto& entry : world.identity().mCharacters)
            insertRoster(world, entry.first);
        transaction.commit();
    }

    WorldSession WorldStore::restore(
        const WorldSession& content, const Content::Config& config, std::int64_t& version) const
    {
        sqlite3& db = *mDatabase;
        Sqlite3::Statement metadata(db, Query{ "SELECT version, id, fingerprint, cell FROM world" });
        if (!Sqlite3::executeStep(db, metadata))
            throw std::runtime_error("Missing multiplayer world metadata");

        std::string id, fingerprint, cell;
        auto fields = std::tie(version, id, fingerprint, cell);
        Sqlite3::getColumns(db, *metadata.mHandle, fields);
        if (Sqlite3::executeStep(db, metadata) || (version != 1 && version != formatVersion)
            || id != config.mWorldId->toString())
            throw std::runtime_error("Invalid multiplayer world ID or unsupported save version");
        if (fingerprint != digest(content) || !Misc::StringUtils::ciEqual(cell, config.mCell))
            throw std::runtime_error("Saved world does not match the selected content or cell");

        Sqlite3::Statement files(db, Query{ "SELECT filename FROM content ORDER BY load_order" });
        for (const auto& path : config.mContent)
        {
            std::string filename;
            if (!Sqlite3::executeStep(db, files))
                throw std::runtime_error("Incomplete saved content list");
            Sqlite3::getRow(db, *files.mHandle, filename);
            if (filename != Content::logicalName(path))
                throw std::runtime_error("Saved content order differs from selected content");
        }
        if (Sqlite3::executeStep(db, files))
            throw std::runtime_error("Unexpected file in saved content list");

        const DoorState state = readDoor(content.door().mId);
        WorldIdentity identity{ *config.mWorldId, {}, {} };
        const auto sql = version == 1
            ? "SELECT account, character, 0, 'Player', 0, 0 FROM characters"
            : "SELECT account, character, slot, name, x, y FROM characters ORDER BY account, slot";
        Sqlite3::Statement roster(db, Query{ sql });
        while (Sqlite3::executeStep(db, roster))
        {
            std::string accountText, characterText, name;
            std::int64_t slot, x, y;
            auto row = std::tie(accountText, characterText, slot, name, x, y);
            Sqlite3::getColumns(db, *roster.mHandle, row);
            const auto account = AccountId::parse(accountText);
            const auto character = CharacterId::parse(characterText);
            if (!account || !character || !std::in_range<std::int32_t>(x) || !std::in_range<std::int32_t>(y))
                throw std::runtime_error("Invalid multiplayer character");
            auto& list = identity.mCharacters[*account];
            if (list.size() >= maxCharacters || !std::cmp_equal(slot, list.size()))
                throw std::runtime_error("Invalid multiplayer character slot");
            list.push_back({ *character, std::move(name) });
            identity.mPositions.emplace(
                *character, WorldPosition{ static_cast<std::int32_t>(x), static_cast<std::int32_t>(y) });
        }

        return WorldSession(content.fingerprint(), state, std::move(identity));
    }

    DoorState WorldStore::readDoor(std::uint32_t expectedId) const
    {
        sqlite3& db = *mDatabase;
        Sqlite3::Statement doors(db, Query{ "SELECT id, revision, opened FROM doors" });
        if (!Sqlite3::executeStep(db, doors))
            throw std::runtime_error("Missing saved door");

        std::int64_t id, revision, opened;
        auto fields = std::tie(id, revision, opened);
        Sqlite3::getColumns(db, *doors.mHandle, fields);
        if (Sqlite3::executeStep(db, doors) || id != expectedId || revision < 0
            || revision > std::numeric_limits<std::uint32_t>::max() || opened != revision % 2)
            throw std::runtime_error("Invalid saved door state");
        return { expectedId, static_cast<std::uint32_t>(revision), opened != 0 };
    }

    void WorldStore::backup(const std::filesystem::path& path) const
    {
        auto previous = Sqlite3::makeDb(Files::pathToUnicodeString(path), "");
        auto* backup = sqlite3_backup_init(previous.get(), "main", mDatabase.get(), "main");
        if (!backup)
            throw std::runtime_error(sqlite3_errmsg(previous.get()));
        const int result = sqlite3_backup_step(backup, -1);
        const int finish = sqlite3_backup_finish(backup);
        if (result != SQLITE_DONE || finish != SQLITE_OK)
            throw std::runtime_error("Could not back up multiplayer world");
    }

    void WorldStore::migrateRoster(const WorldSession& world)
    {
        Sqlite3::Transaction transaction(*mDatabase);
        executeSql(*mDatabase, "DROP TABLE characters");
        executeSql(*mDatabase, characterSchema);
        for (const auto& entry : world.identity().mCharacters)
            insertRoster(world, entry.first);
        writeRow(*mDatabase, "UPDATE world SET version = ?", formatVersion);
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
                "INSERT INTO characters (character, account, slot, name, x, y) VALUES (?, ?, ?, ?, ?, ?)",
                character.mId.toString(), account.toString(), slot++, character.mName, position.mX, position.mY);
        }
    }

    void WorldStore::saveRoster(const WorldSession& world, AccountId account)
    {
        // Slot zero is the default. Reorder only this account's bounded list, atomically.
        Sqlite3::Transaction transaction(*mDatabase);
        Sqlite3::Statement remove(*mDatabase, Query{ "DELETE FROM characters WHERE account = ?" });
        Sqlite3::execute(*mDatabase, remove, account.toString());
        insertRoster(world, account);
        transaction.commit();
    }

    void WorldStore::savePositions(const WorldSession& world, std::span<const ActorState> updates)
    {
        Sqlite3::Transaction transaction(*mDatabase);
        for (const auto& actor : updates)
        {
            const auto& player = world.players().at(actor.mId);
            writeRow(*mDatabase, "UPDATE characters SET x = ?, y = ? WHERE character = ?", actor.mX, actor.mY,
                player.mCharacter.toString());
        }
        transaction.commit();
    }

    void WorldStore::updateDoor(DoorState door)
    {
        writeRow(*mDatabase, "UPDATE doors SET revision = ?, opened = ? WHERE id = ?", std::int64_t(door.mRevision),
            int(door.mOpen), std::int64_t(door.mId));
    }
}
