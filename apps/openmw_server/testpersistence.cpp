#include <components/persistence/database.hpp>
#include <components/persistence/store.hpp>

#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
    using namespace Persistence;

    void require(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void expectFailure(const auto& operation, const char* message)
    {
        try
        {
            operation();
        }
        catch (const std::exception&)
        {
            return;
        }
        throw std::runtime_error(message);
    }

    void verifySerialization()
    {
        const Value nested{ Value::Array{ Value{}, Value{ true }, Value{ false }, Value{ 2.5 },
            Value{ std::numeric_limits<std::int64_t>::min() }, Value{ std::string("a\0b", 3) } } };
        const Value data{ Value::Map{ { "items", nested }, { "empty", Value{ Value::Map{} } } } };
        auto bytes = serialize(data);
        require(deserialize(bytes) == data, "Nested value failed to round trip");
        require(serialize(deserialize(bytes)) == bytes, "Encoding is unstable");

        const std::vector<std::byte> integer{ std::byte{ 1 }, std::byte{ 3 }, std::byte{ 2 }, std::byte{ 1 },
            std::byte{}, std::byte{}, std::byte{}, std::byte{}, std::byte{}, std::byte{} };
        require(serialize(Value{ std::int64_t(258) }) == integer, "Integer encoding changed");

        for (std::size_t size = 0; size < bytes.size(); ++size)
            expectFailure([&] { deserialize(std::span(bytes).first(size)); }, "Accepted truncated value");

        bytes.push_back(std::byte{ 0 });
        expectFailure([&] { deserialize(bytes); }, "Accepted trailing bytes");
        bytes.pop_back();
        bytes.front() = std::byte{ 2 };
        expectFailure([&] { deserialize(bytes); }, "Accepted newer encoding");
        bytes.front() = std::byte{ 1 };
        bytes[1] = std::byte{ 255 };
        expectFailure([&] { deserialize(bytes); }, "Accepted unknown tag");

        expectFailure([] { serialize(Value{ std::numeric_limits<double>::infinity() }); }, "Accepted infinity");
        expectFailure([] { serialize(Value{ std::string(maxValueBytes, 'a') }); }, "Accepted oversized value");
        Value deep;
        for (int i = 0; i < 40; ++i)
            deep = Value{ Value::Array{ deep } };
        expectFailure([&] { serialize(deep); }, "Accepted excessive nesting");
        expectFailure([] { serialize(Value{ Value::Array(65536) }); }, "Accepted excessive node count");
    }

    const Schema game{ { Domain::Game, "example.game" }, 1 };
    const Schema script{ { Domain::Script, "example.game" }, 1 };
    const Key world{ Scope::World, "", "state" };
    const Key character{ Scope::Character, "id", "state" };
    const Key local{ Scope::CharacterWorld, "id", "state" };
    const Key object{ Scope::Object, "id", "state" };

    void verifyScopes(Store& store)
    {
        require(!store.version(game.mNamespace), "New database contains game data");
        expectFailure([&] { store.write(game, world, {}); }, "Accepted unregistered namespace");
        store.registerNamespace(game);
        store.registerNamespace(game);
        store.registerNamespace(script);
        const Schema another{ { Domain::Game, "example.other" }, 7 };
        store.registerNamespace(another);

        auto batch = store.transaction();
        store.write(game, world, {});
        store.write(game, character, Value{ true });
        store.write(game, local, Value{ false });
        store.write(game, object, Value{ 4.5 });
        store.write(script, world, Value{ 1.5 });
        store.write(another, world, Value{ 2.5 });
        batch.commit();

        require(store.read(game, world) == Value{}, "Stored null became a missing key");
        require(store.read(game, character) == Value{ true } && store.read(game, local) == Value{ false }
                && store.read(game, object) == Value{ 4.5 },
            "Scopes overlap");
        require(!store.read(game, { Scope::Character, "other", "state" }), "Subject IDs overlap");
        require(store.read(script, world) == Value{ 1.5 } && store.read(another, world) == Value{ 2.5 },
            "Domains or namespaces overlap");
        require(store.keys(game) == std::vector<Key>{ world, character, local, object }, "Unexpected key listing");
        require(store.erase(game, world) && !store.erase(game, world) && !store.read(game, world),
            "Failed to erase one key");

        expectFailure([&] { store.registerNamespace({ { Domain::Game, "bad..name" }, 1 }); }, "Invalid namespace");
        expectFailure([&] { store.registerNamespace({ game.mNamespace, 0 }); }, "Accepted schema version zero");
        expectFailure([&] { store.write(game, { Scope::World, "id", "x" }, {}); }, "World has a subject");
        expectFailure([&] { store.write(game, { Scope::Object, "", "x" }, {}); }, "Object without a subject");
        expectFailure([&] { store.write(game, { Scope::Character, "id", "" }, {}); }, "Accepted empty key");
        store.validate();
    }

    void verifyMigration(Store& store)
    {
        const Schema next{ game.mNamespace, 2 };
        {
            auto batch = store.transaction();
            store.erase(game, object);
            store.erase(script, world);
        }
        require(store.read(game, object) && store.read(script, world), "Partial cross-namespace rollback");

        expectFailure(
            [&] {
                store.migrate(game, 2, [&] {
                    store.erase(game, character);
                    store.write(game, object, Value{ false });
                    throw std::runtime_error("Simulated migration failure");
                });
            },
            "Migration failure ignored");
        require(store.version(game.mNamespace) == 1 && store.read(game, character) == Value{ true }
                && store.read(game, object) == Value{ 4.5 },
            "Migration was not atomic");

        store.migrate(game, 2, [&] { store.write(game, character, Value{ 8.5 }); });
        require(store.read(next, character) == Value{ 8.5 }, "Migration did not persist new value");
        require(store.version(script.mNamespace) == 1 && store.read(script, world) == Value{ 1.5 },
            "Migration affected an unrelated namespace");
        expectFailure([&] { store.registerNamespace(game); }, "Silently downgraded namespace");
        expectFailure([&] { store.migrate(next, 1, [] {}); }, "Accepted downgrade");
        expectFailure([&] { store.write(game, character, {}); }, "Stale schema allowed to write");
        expectFailure([&] { store.read(game, character); }, "Stale schema allowed to read");
        store.validate();
    }
}

int main()
{
    try
    {
        verifySerialization();
        auto db = Persistence::openDatabase(":memory:");
        Persistence::Store store(*db);
        store.createSchema();
        verifyScopes(store);
        verifyMigration(store);
        Persistence::executeSql(*db, "UPDATE records SET value = X'FFFF'");
        expectFailure([&] { store.validate(); }, "Accepted corrupted records");
        std::cout << "Verified persistence scopes, serialization and atomic schema migrations.\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
