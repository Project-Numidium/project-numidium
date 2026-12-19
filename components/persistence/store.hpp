#ifndef NUMIDIUM_COMPONENTS_PERSISTENCE_STORE_H
#define NUMIDIUM_COMPONENTS_PERSISTENCE_STORE_H

#include "serialization.hpp"

#include <components/sqlite3/transaction.hpp>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Persistence
{
    enum class Domain
    {
        Game = 1,
        Script = 2
    };

    struct Namespace
    {
        Domain mDomain;
        std::string mName;
    };

    struct Schema
    {
        Namespace mNamespace;
        int mVersion;
    };

    // Each database describes one world. Character records can travel with the character.
    // CharacterWorld records stay in this world when the character is exported.
    enum class Scope
    {
        World = 1,
        Character = 2,
        CharacterWorld = 3,
        Object = 4
    };

    struct Key
    {
        Scope mScope;
        std::string mSubject; // Empty for World, otherwise a persistent character or object ID.
        std::string mName;

        bool operator==(const Key&) const = default;
    };

    // A view over the same connection used by the engine's save tables.
    class Store
    {
    public:
        explicit Store(sqlite3& db)
            : mDb(db)
        {
        }

        void createSchema();
        void validate() const;

        std::optional<int> version(const Namespace& ns) const;
        void registerNamespace(const Schema& schema);
        // Use the current schema in the callback. The version advances only if all writes succeed.
        void migrate(const Schema& current, int nextVersion, const std::function<void()>& change);

        std::vector<Key> keys(const Schema& schema) const;
        std::optional<Value> read(const Schema& schema, const Key& key) const;
        void write(const Schema& schema, const Key& key, const Value& value);
        bool erase(const Schema& schema, const Key& key);

        [[nodiscard]] Sqlite3::Transaction transaction() { return Sqlite3::Transaction(mDb); }

    private:
        void requireSchema(const Schema& schema) const;
        sqlite3& mDb;
    };
}

#endif
