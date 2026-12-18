#include "charactersave.hpp"

#include <components/misc/strings/conversion.hpp>
#include <components/persistence/database.hpp>
#include <components/persistence/query.hpp>

namespace Network
{
    namespace
    {
        using Persistence::Query;
        using Persistence::Value;

        std::filesystem::path filename(const std::filesystem::path& root)
        {
            return root / "multiplayer" / "characters.sqlite3";
        }
    }

    std::string characterContent(const WorldSession& world)
    {
        const auto fingerprint = world.fingerprint();
        return Misc::StringUtils::toHex({ reinterpret_cast<const char*>(fingerprint.data()), fingerprint.size() });
    }

    std::string characterContent(sqlite3& db)
    {
        Sqlite3::Statement exists(
            db, Query{ "SELECT 1 FROM sqlite_master WHERE name='compatibility' AND type='table'" });
        if (!Sqlite3::executeStep(db, exists))
            return {};
        Sqlite3::Statement query(db, Query{ "SELECT fingerprint FROM compatibility" });
        std::string result;
        if (Sqlite3::executeStep(db, query))
            Sqlite3::getRow(db, *query.mHandle, result);
        return result;
    }

    std::vector<CharacterSummary> savedCharacters(const std::filesystem::path& root, std::string_view content)
    {
        std::vector<CharacterSummary> result;
        if (!std::filesystem::is_regular_file(filename(root)) || content.empty())
            return result;
        const auto owner = loadOrCreateAccountId(root).toString();
        auto db = readSave(filename(root));
        Sqlite3::Statement query(*db,
            Query{ "SELECT id,name,class,level,stamp FROM characters "
                   "WHERE owner=? AND content=? ORDER BY stamp DESC" });
        Sqlite3::prepare(*db, query, owner, content);
        while (Sqlite3::executeStep(*db, query))
        {
            std::string id, name, job;
            std::int64_t stamp;
            double level;
            auto fields = std::tie(id, name, job, level, stamp);
            Sqlite3::getColumns(*db, *query.mHandle, fields);
            auto& entry = result.emplace_back(CharacterSummary{ CharacterId::parse(id).value(), name, {}, job, level });
            entry.mTime = stamp;
        }
        return result;
    }

    std::optional<CharacterSave> savedCharacter(
        const std::filesystem::path& root, CharacterId id, std::string_view content)
    {
        if (!std::filesystem::is_regular_file(filename(root)))
            return {};
        auto db = readSave(filename(root));
        const auto owner = loadOrCreateAccountId(root).toString();
        const auto key = id.toString();
        Sqlite3::Statement query(
            *db, Query{ "SELECT name,data,world FROM characters WHERE owner=? AND id=? AND content=?" });
        Sqlite3::prepare(*db, query, owner, key, content);
        if (!Sqlite3::executeStep(*db, query))
            return {};
        CharacterSave result{ id, {}, {} };
        std::string world;
        auto fields = std::tie(result.mName, result.mData, world);
        Sqlite3::getColumns(*db, *query.mHandle, fields);
        result.mSource = WorldId::parse(world);
        return result;
    }

    void writeCharacter(
        const std::filesystem::path& root, WorldId world, const CharacterSave& save, std::string_view expectedContent)
    {
        if (save.mData.empty() || save.mData.size() > Persistence::maxValueBytes)
            throw std::runtime_error("Invalid character size");
        auto data = Persistence::deserialize(save.mData);
        const auto& fields = std::get<Value::Map>(data.mData);
        const auto& fingerprint = std::get<std::string>(fields.at("content").mData);
        const auto& name = std::get<std::string>(fields.at("name").mData);
        const auto& job = std::get<std::string>(fields.at("class").mData);
        const auto level = std::get<double>(fields.at("level").mData);
        if (std::get<std::int64_t>(fields.at("version").mData) != 1 || !validCharacterName(name)
            || fingerprint.size() != 64 || job.size() > 256
            || (!expectedContent.empty() && fingerprint != expectedContent)
            || !std::holds_alternative<Value::Map>(fields.at("mechanics").mData)
            || !std::holds_alternative<Value::Array>(fields.at("items").mData))
            throw std::runtime_error("Invalid character profile");
        const auto owner = loadOrCreateAccountId(root).toString();
        std::filesystem::create_directories(filename(root).parent_path());
        auto db = Persistence::openDatabase(filename(root));
        Persistence::executeSql(*db,
            "CREATE TABLE IF NOT EXISTS characters(owner TEXT, id TEXT, content TEXT,"
            "world TEXT, name TEXT, class TEXT, level REAL, stamp INTEGER, data BLOB, PRIMARY KEY(owner,id))");
        Persistence::writeRow(*db, "INSERT OR REPLACE INTO characters VALUES(?,?,?,?,?,?,?,?,?)", owner,
            save.mId.toString(), fingerprint, world.toString(), name, job, level, saveTime(), save.mData);
    }
}
