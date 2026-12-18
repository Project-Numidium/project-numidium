#include "database.hpp"

#include <components/files/conversion.hpp>

#include <sqlite3.h>

#include <stdexcept>

namespace Persistence
{
    Sqlite3::Db openDatabase(const std::filesystem::path& path)
    {
        return Sqlite3::makeDb(Files::pathToUnicodeString(path),
            "PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON; PRAGMA locking_mode=EXCLUSIVE; "
            "PRAGMA synchronous=FULL; BEGIN EXCLUSIVE; COMMIT;");
    }

    void executeSql(sqlite3& database, const char* sql)
    {
        if (sqlite3_exec(&database, sql, nullptr, nullptr, nullptr) != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(&database));
    }

    void backupDatabase(sqlite3& database, const std::filesystem::path& path)
    {
        auto previous = Sqlite3::makeDb(Files::pathToUnicodeString(path), "");
        copyDatabase(database, *previous);
    }

    void copyDatabase(sqlite3& database, sqlite3& destination)
    {
        auto* backup = sqlite3_backup_init(&destination, "main", &database, "main");
        if (!backup)
            throw std::runtime_error(sqlite3_errmsg(&destination));
        const int result = sqlite3_backup_step(backup, -1);
        const int finish = sqlite3_backup_finish(backup);
        if (result != SQLITE_DONE || finish != SQLITE_OK)
            throw std::runtime_error("Could not back up save database");
    }
}
