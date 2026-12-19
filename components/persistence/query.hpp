#ifndef NUMIDIUM_COMPONENTS_PERSISTENCE_QUERY_H
#define NUMIDIUM_COMPONENTS_PERSISTENCE_QUERY_H

#include <components/sqlite3/request.hpp>

namespace Persistence
{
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
            throw std::runtime_error("Expected to update one persistent record");
    }
}
#endif
