#ifndef NUMIDIUM_COMPONENTS_PERSISTENCE_DATABASE_H
#define NUMIDIUM_COMPONENTS_PERSISTENCE_DATABASE_H

#include <components/sqlite3/db.hpp>

#include <filesystem>

namespace Persistence
{
    // One writer per save. The caller validates the world before replacing its backup.
    Sqlite3::Db openDatabase(const std::filesystem::path& path);
    void copyDatabase(sqlite3& database, sqlite3& destination);
    void backupDatabase(sqlite3& database, const std::filesystem::path& path);
    void executeSql(sqlite3& database, const char* sql);
}

#endif
