#include "campaign.hpp"
#include "character.hpp"

#include <components/files/conversion.hpp>
#include <components/luav2/gameidentity.hpp>
#include <components/persistence/database.hpp>
#include <components/persistence/query.hpp>
#include <components/persistence/store.hpp>

#include <algorithm>
#include <chrono>
#include <components/debug/debuglog.hpp>
#include <cstring>

namespace Network
{
    using Persistence::Query;

    std::vector<std::string> savedContentFiles(sqlite3& db)
    {
        std::vector<std::string> files;
        Sqlite3::Statement statement(db, Query{ "SELECT filename FROM content ORDER BY load_order" });
        while (Sqlite3::executeStep(db, statement))
            Sqlite3::getRow(db, *statement.mHandle, files.emplace_back());
        return files;
    }

    std::string savedGameId(sqlite3& db)
    {
        Sqlite3::Statement metadata(db, Query{ "SELECT version FROM world" });
        std::int64_t version = 0;
        if (Sqlite3::executeStep(db, metadata))
            Sqlite3::getRow(db, *metadata.mHandle, version);
        if (version < 1 || version > worldFormatVersion || Sqlite3::executeStep(db, metadata))
            throw std::runtime_error("Invalid saved world version");

        const auto inferred = LuaV2::gameId(savedContentFiles(db));
        if (inferred.empty())
            throw std::runtime_error("Missing saved content manifest");
        if (version < 7)
            return inferred;

        Sqlite3::Statement identity(db, Query{ "SELECT game_id FROM world" });
        std::string stored;
        if (Sqlite3::executeStep(db, identity))
            Sqlite3::getRow(db, *identity.mHandle, stored);
        if (stored != inferred)
            throw std::runtime_error("Saved game identity disagrees with the content manifest");
        return stored;
    }

    void checkGame(sqlite3& db, std::string_view gameId)
    {
        if (savedGameId(db) != gameId)
            throw std::runtime_error("Saved world belongs to a different game");
    }

    std::filesystem::path snapshotPath(const std::filesystem::path& directory, SnapshotId id)
    {
        return directory / "snapshots" / (id.toString() + ".sqlite3");
    }

    void checkSnapshot(sqlite3& db, WorldId world, AccountId account, CharacterId character, std::string_view gameId)
    {
        checkGame(db, gameId);
        Sqlite3::Statement check(db,
            Query{ "SELECT 1 FROM world,slot,characters WHERE world.id=?"
                   " AND characters.account=? AND characters.character=? AND slot.subject=characters.character" });
        const auto id = world.toString();
        const auto owner = account.toString();
        const auto subject = character.toString();
        Sqlite3::prepare(db, check, id, owner, subject);
        if (!Sqlite3::executeStep(db, check))
            throw std::runtime_error("Snapshot does not belong to this world and character");
    }

    std::vector<Snapshot> snapshots(const std::filesystem::path& directory, WorldId world, AccountId account,
        CharacterId character, std::string_view gameId)
    {
        std::vector<Snapshot> result;
        if (!std::filesystem::is_directory(directory / "snapshots"))
            return result;
        for (const auto& entry : std::filesystem::directory_iterator(directory / "snapshots"))
        {
            const auto id = SnapshotId::parse(entry.path().stem().string());
            if (!id || entry.path().extension() != ".sqlite3")
                continue;
            try
            {
                auto db = readSave(entry.path());
                Sqlite3::Statement slot(*db, Query{ "SELECT subject,description,kind FROM slot" });
                if (!Sqlite3::executeStep(*db, slot))
                    continue;
                std::string subject, description, kind;
                auto fields = std::tie(subject, description, kind);
                Sqlite3::getColumns(*db, *slot.mHandle, fields);
                if (subject != character.toString())
                    continue;
                checkSnapshot(*db, world, account, character, gameId);
                const auto characters = readCharacters(*db, account);
                const auto it = std::ranges::find(characters, character, &CharacterSummary::mId);
                if (it != characters.end())
                    result.push_back({ *id, description, kind, *it, savedContentFiles(*db) });
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Skipping unreadable snapshot " << entry.path() << ": " << error.what();
            }
        }
        std::ranges::sort(result, std::greater{}, [](const auto& entry) { return entry.mProfile.mTime; });
        return result;
    }

    SnapshotId createSnapshot(sqlite3& db, const std::filesystem::path& directory, AccountId account,
        CharacterId character, std::string_view name, std::string_view kind, std::optional<SnapshotId> overwrite,
        int limit)
    {
        if (name.size() > 256 || name.find_first_not_of(" \r\n\t") == std::string_view::npos
            || (kind != "Manual" && kind != "Quick" && kind != "Auto"))
            throw std::invalid_argument("Invalid save name or category");
        const auto gameId = savedGameId(db);
        const auto world = WorldId::parse(directory.filename().string()).value();
        if (kind != "Manual")
        {
            auto slots = snapshots(directory, world, account, character, gameId);
            std::erase_if(slots, [&](const Snapshot& slot) { return slot.mKind != kind; });
            if (std::ssize(slots) >= std::max(1, limit))
                overwrite = slots.back().mId;
        }
        const auto id = overwrite.value_or(SnapshotId::generate());
        const auto path = snapshotPath(directory, id);
        std::filesystem::create_directories(path.parent_path());
        if (overwrite)
            checkSnapshot(*readSave(path), world, account, character, gameId);

        // SQLite rolls back a failed backup. Publish the header and world as one unit.
        auto copy = Sqlite3::makeDb("", "PRAGMA trusted_schema=OFF;");
        Persistence::copyDatabase(db, *copy);
        Persistence::executeSql(
            *copy, "DROP TABLE IF EXISTS slot; CREATE TABLE slot(subject TEXT, description TEXT, kind TEXT)");
        Persistence::writeRow(*copy, "INSERT INTO slot VALUES(?,?,?)", character.toString(), name, kind);
        checkSnapshot(*copy, world, account, character, gameId);
        Persistence::backupDatabase(*copy, path);
        return id;
    }

    std::int64_t saveTime()
    {
        return std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    }

    Sqlite3::Db readSave(const std::filesystem::path& file)
    {
        if (!std::filesystem::is_regular_file(file))
            throw std::runtime_error("Save not found");
        return Sqlite3::makeDb(Files::pathToUnicodeString(file), "PRAGMA trusted_schema=OFF; PRAGMA query_only=ON;");
    }

    std::int64_t createdTime(sqlite3& db)
    {
        Sqlite3::Statement exists(db, Query{ "SELECT 1 FROM sqlite_master WHERE type='table' AND name='creation'" });
        if (!Sqlite3::executeStep(db, exists))
            return 0;
        Sqlite3::Statement date(db, Query{ "SELECT created FROM creation" });
        std::int64_t result = 0;
        if (Sqlite3::executeStep(db, date))
            Sqlite3::getRow(db, *date.mHandle, result);
        return result;
    }

    void initializeMetadata(sqlite3& db, std::int64_t created)
    {
        Persistence::executeSql(db,
            "CREATE TABLE IF NOT EXISTS creation(created INTEGER NOT NULL);"
            "CREATE TABLE IF NOT EXISTS preview(character TEXT PRIMARY KEY, stamp INTEGER, maxhealth REAL,"
            "played REAL, image BLOB);");
        if (created)
            Persistence::writeRow(db, "INSERT INTO creation VALUES (?)", created);
    }

    namespace
    {
        template <typename T>
        void readField(const Persistence::Value& data, const char* group, const char* key, T& result)
        {
            const auto& rows = std::get<Persistence::Value::Map>(data.mData);
            if (!rows.contains(group))
                return;
            const auto& fields = std::get<Persistence::Value::Map>(rows.at(group).mData);
            if (fields.contains(key))
                if (const auto* value = std::get_if<T>(&fields.at(key).mData))
                    result = *value;
        }
    }

    std::vector<CharacterSummary> readCharacters(sqlite3& db, AccountId account)
    {
        std::vector<CharacterSummary> result;
        Persistence::Store store(db);
        const Persistence::Schema simulation{ { Persistence::Domain::Game, "simulation" }, 1 };
        const bool hasStats = store.version(simulation.mNamespace).has_value();
        const Persistence::Schema pages{ { Persistence::Domain::Script, "pages" }, 1 };
        const bool hasPages = store.version(pages.mNamespace).has_value();
        Sqlite3::Statement exists(db, Query{ "SELECT 1 FROM sqlite_master WHERE type='table' AND name='preview'" });
        const bool hasPreviews = Sqlite3::executeStep(db, exists);
        Sqlite3::Statement metadata(db, Query{ "SELECT version FROM world" });
        if (!Sqlite3::executeStep(db, metadata))
            throw std::runtime_error("Missing world version");
        std::int64_t version;
        Sqlite3::getRow(db, *metadata.mHandle, version);
        const char* sql = "SELECT character,name,cell FROM characters WHERE account=? ORDER BY slot";
        if (version == 1)
            sql = "SELECT character,'Player','' FROM characters WHERE account=?";
        else if (version < 5)
            sql = "SELECT character,name,'' FROM characters WHERE account=? ORDER BY slot";
        Sqlite3::Statement rows(db, Query{ sql });
        const auto owner = account.toString();
        Sqlite3::prepare(db, rows, owner);
        while (Sqlite3::executeStep(db, rows))
        {
            std::string id, name, cell;
            auto row = std::tie(id, name, cell);
            Sqlite3::getColumns(db, *rows.mHandle, row);
            if (cell.starts_with("cell:"))
                cell.erase(0, 5);
            auto& summary = result.emplace_back(CharacterSummary{ CharacterId::parse(id).value(), name, cell, {} });
            if (hasStats)
            {
                const auto data = store.read(simulation, { Persistence::Scope::Character, id, "mechanics" });
                if (data)
                {
                    readField(*data, "MWProfile", "Name", summary.mName);
                    readField(*data, "MWProfile", "Class", summary.mClass);
                    readField(*data, "Vitals", "Level", summary.mLevel);
                    readField(*data, "Vitals", "Health", summary.mHealth);
                }
            }
            if (hasPages)
            {
                if (const auto profile = store.read(pages, { Persistence::Scope::Character, id, "Profile/Identity" }))
                {
                    if (const auto* fields = std::get_if<Persistence::Value::Map>(&profile->mData))
                        if (const auto field = fields->find("Name"); field != fields->end())
                            if (const auto* value = std::get_if<std::string>(&field->second.mData);
                                value && validCharacterName(*value))
                                summary.mName = *value;
                }
            }
            if (!hasPreviews)
                continue;
            Sqlite3::Statement preview(db,
                Query{ "SELECT stamp,maxhealth,played,coalesce(length(image),0)"
                       " FROM preview WHERE character=?" });
            Sqlite3::prepare(db, preview, id);
            if (Sqlite3::executeStep(db, preview))
            {
                std::int64_t bytes;
                auto fields = std::tie(summary.mTime, summary.mMaxHealth, summary.mPlayed, bytes);
                Sqlite3::getColumns(db, *preview.mHandle, fields);
                summary.mScreenshot = bytes > 0;
            }
        }
        return result;
    }

    void savePreview(sqlite3& db, CharacterId character, const std::vector<char>& jpeg, double health, double played)
    {
        std::vector<std::byte> bytes(jpeg.size());
        if (!jpeg.empty())
            std::memcpy(bytes.data(), jpeg.data(), jpeg.size());
        Persistence::writeRow(db, "INSERT OR REPLACE INTO preview VALUES(?,?,?,?,?)", character.toString(), saveTime(),
            health, played, bytes);
    }

    std::vector<char> readPreview(sqlite3& db, CharacterId character)
    {
        Sqlite3::Statement image(
            db, Query{ "SELECT image FROM preview WHERE character=? AND length(image) BETWEEN 1 AND 4194304" });
        const auto id = character.toString();
        Sqlite3::prepare(db, image, id);
        if (!Sqlite3::executeStep(db, image))
            return {};
        std::vector<std::byte> bytes;
        Sqlite3::getRow(db, *image.mHandle, bytes);
        std::vector<char> result(bytes.size());
        std::memcpy(result.data(), bytes.data(), bytes.size());
        return result;
    }
}
