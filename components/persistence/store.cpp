#include "store.hpp"

#include "database.hpp"
#include "query.hpp"

#include <limits>
#include <tuple>

namespace Persistence
{
    namespace
    {
        void checkNamespace(const Namespace& ns)
        {
            if (ns.mDomain != Domain::Game && ns.mDomain != Domain::Script)
                throw std::invalid_argument("Unknown persistence domain");

            const auto& name = ns.mName;
            constexpr std::string_view allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-";
            if (name.empty() || name.size() > 128 || name.front() == '.' || name.back() == '.'
                || name.find("..") != std::string::npos || name.find_first_not_of(allowed) != std::string::npos)
                throw std::invalid_argument("Invalid persistence namespace");
        }

        void checkKey(const Key& key)
        {
            if (key.mScope < Scope::World || key.mScope > Scope::Object)
                throw std::invalid_argument("Unknown persistence scope");
            if (key.mSubject.empty() != (key.mScope == Scope::World) || key.mSubject.size() > 256
                || key.mSubject.find('\0') != std::string::npos)
                throw std::invalid_argument("Invalid persistence subject for scope");
            if (key.mName.empty() || key.mName.size() > 256 || key.mName.find('\0') != std::string::npos)
                throw std::invalid_argument("Invalid persistence key");
        }

        int checkedVersion(std::int64_t version)
        {
            if (version <= 0 || version > std::numeric_limits<int>::max())
                throw std::invalid_argument("Invalid persistence schema version");
            return static_cast<int>(version);
        }

        Value readPayload(sqlite3_stmt& statement, int column)
        {
            if (sqlite3_column_type(&statement, column) != SQLITE_BLOB)
                throw std::runtime_error("Expected a binary persistence payload");
            const int size = sqlite3_column_bytes(&statement, column);
            if (size <= 0 || std::size_t(size) > maxValueBytes)
                throw std::runtime_error("Invalid persistence payload");
            const auto* data = static_cast<const std::byte*>(sqlite3_column_blob(&statement, column));
            if (!data)
                throw std::runtime_error("Missing persistence payload");
            return deserialize({ data, static_cast<std::size_t>(size) });
        }

        Key readKey(sqlite3& db, sqlite3_stmt& statement)
        {
            std::int64_t scope;
            Key key;
            auto fields = std::tie(scope, key.mSubject, key.mName);
            Sqlite3::getColumns(db, statement, fields);
            if (scope < int(Scope::World) || scope > int(Scope::Object))
                throw std::runtime_error("Invalid saved persistence scope");
            key.mScope = static_cast<Scope>(scope);
            checkKey(key);
            return key;
        }
    }

    void Store::createSchema()
    {
        executeSql(mDb, R"(
            CREATE TABLE namespaces (
                domain INTEGER NOT NULL CHECK (domain IN (1, 2)),
                name TEXT NOT NULL,
                version INTEGER NOT NULL CHECK (version > 0),
                PRIMARY KEY (domain, name)
            ) STRICT;
            CREATE TABLE records (
                domain INTEGER NOT NULL,
                namespace TEXT NOT NULL,
                scope INTEGER NOT NULL CHECK (scope BETWEEN 1 AND 4),
                subject TEXT NOT NULL,
                key TEXT NOT NULL,
                value BLOB NOT NULL,
                PRIMARY KEY (domain, namespace, scope, subject, key),
                FOREIGN KEY (domain, namespace) REFERENCES namespaces(domain, name),
                CHECK ((scope = 1) = (subject = ''))
            ) STRICT;
        )");
    }

    void Store::validate() const
    {
        Sqlite3::Statement namespaces(mDb, Query{ "SELECT domain, name, version FROM namespaces" });
        while (Sqlite3::executeStep(mDb, namespaces))
        {
            std::int64_t domain, version;
            std::string name;
            auto fields = std::tie(domain, name, version);
            Sqlite3::getColumns(mDb, *namespaces.mHandle, fields);
            if (domain != int(Domain::Game) && domain != int(Domain::Script))
                throw std::runtime_error("Invalid saved persistence domain");
            checkNamespace({ static_cast<Domain>(domain), std::move(name) });
            checkedVersion(version);
        }

        Sqlite3::Statement foreignKeys(mDb, Query{ "PRAGMA foreign_key_check(records)" });
        if (Sqlite3::executeStep(mDb, foreignKeys))
            throw std::runtime_error("Persistent record references a missing namespace");

        Sqlite3::Statement records(mDb, Query{ "SELECT scope, subject, key, value FROM records" });
        while (Sqlite3::executeStep(mDb, records))
        {
            readKey(mDb, *records.mHandle);
            readPayload(*records.mHandle, 3);
        }
    }

    std::optional<int> Store::version(const Namespace& ns) const
    {
        checkNamespace(ns);
        Sqlite3::Statement statement(mDb, Query{ "SELECT version FROM namespaces WHERE domain = ? AND name = ?" });
        Sqlite3::prepare(mDb, statement, int(ns.mDomain), ns.mName);
        if (!Sqlite3::executeStep(mDb, statement))
            return {};
        std::int64_t result;
        Sqlite3::getRow(mDb, *statement.mHandle, result);
        return checkedVersion(result);
    }

    void Store::registerNamespace(const Schema& schema)
    {
        const auto& ns = schema.mNamespace;
        checkedVersion(schema.mVersion);
        if (const auto saved = version(ns))
        {
            if (*saved != schema.mVersion)
                throw std::runtime_error("Persistence schema mismatch for " + ns.mName);
            return;
        }
        writeRow(mDb, "INSERT INTO namespaces (domain, name, version) VALUES (?, ?, ?)", int(ns.mDomain), ns.mName,
            schema.mVersion);
    }

    void Store::requireSchema(const Schema& schema) const
    {
        if (version(schema.mNamespace) != schema.mVersion)
            throw std::runtime_error("Missing or incompatible persistence schema for " + schema.mNamespace.mName);
    }

    void Store::migrate(const Schema& current, int nextVersion, const std::function<void()>& change)
    {
        if (nextVersion <= current.mVersion)
            throw std::invalid_argument("Persistence migration must advance the schema version");

        auto batch = transaction();
        requireSchema(current);
        change();
        const auto& ns = current.mNamespace;
        writeRow(mDb, "UPDATE namespaces SET version = ? WHERE domain = ? AND name = ? AND version = ?", nextVersion,
            int(ns.mDomain), ns.mName, current.mVersion);
        batch.commit();
    }

    std::vector<Key> Store::keys(const Schema& schema) const
    {
        requireSchema(schema);
        const auto& ns = schema.mNamespace;
        Sqlite3::Statement statement(mDb,
            Query{ "SELECT scope, subject, key FROM records "
                   "WHERE domain = ? AND namespace = ? ORDER BY scope, subject, key" });
        Sqlite3::prepare(mDb, statement, int(ns.mDomain), ns.mName);

        std::vector<Key> result;
        while (Sqlite3::executeStep(mDb, statement))
            result.push_back(readKey(mDb, *statement.mHandle));
        return result;
    }

    std::optional<Value> Store::read(const Schema& schema, const Key& key) const
    {
        checkKey(key);
        requireSchema(schema);
        const auto& ns = schema.mNamespace;
        Sqlite3::Statement statement(mDb,
            Query{ "SELECT value FROM records "
                   "WHERE domain = ? AND namespace = ? AND scope = ? AND subject = ? AND key = ?" });
        Sqlite3::prepare(mDb, statement, int(ns.mDomain), ns.mName, int(key.mScope), key.mSubject, key.mName);
        if (!Sqlite3::executeStep(mDb, statement))
            return {};
        return readPayload(*statement.mHandle, 0);
    }

    void Store::write(const Schema& schema, const Key& key, const Value& value)
    {
        checkKey(key);
        requireSchema(schema);
        const auto& ns = schema.mNamespace;
        writeRow(mDb,
            "INSERT INTO records (domain, namespace, scope, subject, key, value) VALUES (?, ?, ?, ?, ?, ?) "
            "ON CONFLICT (domain, namespace, scope, subject, key) DO UPDATE SET value = excluded.value",
            int(ns.mDomain), ns.mName, int(key.mScope), key.mSubject, key.mName, serialize(value));
    }

    bool Store::erase(const Schema& schema, const Key& key)
    {
        checkKey(key);
        requireSchema(schema);
        const auto& ns = schema.mNamespace;
        Sqlite3::Statement statement(mDb,
            Query{ "DELETE FROM records "
                   "WHERE domain = ? AND namespace = ? AND scope = ? AND subject = ? AND key = ?" });
        return Sqlite3::execute(mDb, statement, int(ns.mDomain), ns.mName, int(key.mScope), key.mSubject, key.mName)
            != 0;
    }
}
