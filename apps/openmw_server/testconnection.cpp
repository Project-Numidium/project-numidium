#include <charconv>
#include <chrono>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <thread>

#include <components/esm3/esmwriter.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/network/actorprotocol.hpp>
#include <components/network/characterprotocol.hpp>
#include <components/network/client.hpp>
#include <components/network/content.hpp>
#include <components/network/doorprotocol.hpp>
#include <components/network/protocol.hpp>
#include <components/network/server.hpp>
#include <components/network/session.hpp>
#include <components/persistence/database.hpp>
#include <components/persistence/store.hpp>
#include <components/sqlite3/db.hpp>

void verifyMultiplayerScripts(Network::Content::Config config);

namespace
{
    using Clock = std::chrono::steady_clock;

    using Network::Client;

    bool admitted(Client& client)
    {
        client.poll();
        return client.connected();
    }

    bool closedWithReason(Client& client, std::string_view reason)
    {
        try
        {
            client.poll();
            return false;
        }
        catch (const Network::ConnectionClosed& e)
        {
            if (e.what() != reason)
                throw;
            return true;
        }
    }

    template <class Predicate>
    void waitFor(
        Network::Transport& transport, std::optional<Network::Server>& server, Predicate ready, const char* error)
    {
        const auto deadline = Clock::now() + std::chrono::seconds(4);
        do
        {
            transport.poll();
            if (server)
                server->poll();
            if (ready())
                return;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } while (Clock::now() < deadline);
        throw std::runtime_error(error);
    }

    void writeWorldFixture(const std::filesystem::path& content, std::string_view name)
    {
        std::ofstream output(content, std::ios::binary | std::ios::trunc);
        output.exceptions(std::ios::failbit | std::ios::badbit);
        ESM::ESMWriter writer;
        writer.setVersion();
        writer.setType(0);
        writer.setFormatVersion(ESM::DefaultFormatVersion);
        writer.setRecordCount(2);
        writer.save(output);

        ESM::Door base;
        base.blank();
        base.mId = ESM::RefId::stringRefId("network test door");
        writer.startRecord(ESM::REC_DOOR);
        base.save(writer);
        writer.endRecord(ESM::REC_DOOR);

        ESM::Cell cell;
        cell.blank();
        cell.mName = name;
        cell.mData.mFlags = ESM::Cell::Interior;
        writer.startRecord(ESM::REC_CELL);
        cell.save(writer);
        ESM::CellRef reference = ESM::makeBlankCellRef();
        reference.mRefID = base.mId;
        reference.mRefNum = { 7, 0 };
        reference.mTeleport = true;
        reference.save(writer);
        reference.mRefNum.mIndex = 9;
        reference.mTeleport = false;
        reference.save(writer);
        writer.endRecord(ESM::REC_CELL);
        writer.close();
    }

    void writePlugin(
        const std::filesystem::path& path, std::string_view author, const std::filesystem::path& master = {})
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.exceptions(std::ios::failbit | std::ios::badbit);
        ESM::ESMWriter writer;
        writer.setVersion();
        writer.setType(0);
        writer.setFormatVersion(ESM::DefaultFormatVersion);
        writer.setAuthor(author);
        writer.setRecordCount(master.empty() ? 0 : 1);
        if (!master.empty())
            writer.addMaster(master.filename().string(), std::filesystem::file_size(master));
        writer.save(output);
        if (!master.empty())
        {
            ESM::Cell cell;
            cell.mName = "Network Test Interior";
            cell.mData.mFlags = ESM::Cell::Interior;
            writer.startRecord(ESM::REC_CELL);
            cell.save(writer);
            ESM::CellRef reference = ESM::makeBlankCellRef();
            reference.mRefID = ESM::RefId::stringRefId("network test door");
            reference.mRefNum = { 9, 1 };
            reference.mIsLocked = true;
            reference.mLockLevel = 10;
            reference.save(writer);
            reference.mRefNum.mContentFile = 0;
            reference.mIsLocked = false;
            reference.mLockLevel = 0;
            reference.save(writer);
            writer.endRecord(ESM::REC_CELL);
        }
        writer.close();
    }

    void writeConfig(const std::filesystem::path& path, std::string_view entries, bool overlay = false)
    {
        std::ofstream output(path);
        output.exceptions(std::ios::failbit | std::ios::badbit);
        output << "data=content-match-base\n";
        if (overlay)
            output << "data=content-match-overlay\n";
        output << "cell=Network Test Interior\nport=25567\n" << entries;
    }

    void verifyIdentityStorage(const Network::WorldSession& world)
    {
        using namespace Network;
        const std::filesystem::path profile = "network-test-profile";
        const std::filesystem::path corrupt = "network-test-invalid";
        std::filesystem::create_directories(profile);
        std::filesystem::create_directories(corrupt);
        const auto account = loadOrCreateAccountId(profile);
        if (account != loadOrCreateAccountId(profile) || AccountId::parse(account.toString()) != account
            || AccountId::parse("00000000-0000-0000-0000-000000000000") || AccountId::parse("invalid"))
            throw std::runtime_error("Account ID did not survive a profile reload or accepted invalid input");

        const auto path = corrupt / "multiplayer-account.id";
        std::ofstream(path) << "corrupt\n";
        bool rejected = false;
        try
        {
            loadOrCreateAccountId(corrupt);
        }
        catch (const std::runtime_error&)
        {
            rejected = true;
        }
        std::string original;
        std::ifstream(path) >> original;
        if (!rejected || original != "corrupt")
            throw std::runtime_error("An unreadable account was silently replaced");

        WorldSession fresh(world.fingerprint(), world.door().mId);
        const auto* player = fresh.createCharacter(account, "Player");
        if (!player || fresh.identity().mId == world.identity().mId)
            throw std::runtime_error("New worlds with identical content must have independent identities");
        const auto character = player->mCharacter;
        fresh.removePlayer(player->mActor.mId);
        const auto& identity = fresh.identity();
        if (!fresh.players().empty() || fresh.characters(account).front().mId != character
            || WorldId::parse(identity.mId.toString()) != identity.mId
            || CharacterId::parse(character.toString()) != character)
            throw std::runtime_error("Offline character identity was lost");

        WorldSession restored(world.fingerprint(), world.door().mId, identity);
        const auto* returning = restored.selectCharacter(account, character);
        if (restored.identity().mId != identity.mId || !returning || returning->mCharacter != character)
            throw std::runtime_error("Restoring world identities changed a character");

        const PlayerAssignment assignment{ identity.mId, character, returning->mActor.mId };
        auto packet = makePlayerAssignment(assignment);
        if (!readPlayerAssignment(packet) || readPlayerAssignment(std::span(packet).first(packet.size() - 1)))
            throw std::runtime_error("Invalid assignment packet size handling");
        packet[headerSize + 6] = 0;
        if (readPlayerAssignment(packet))
            throw std::runtime_error("Accepted invalid world ID");
    }

    void verifyCharacterLimits(Network::WorldSession world)
    {
        using namespace Network;
        const auto account = AccountId::generate();
        for (const auto* invalid : { "", " ", " Name", "Name ", "New\nLine", "\xc0\xaf", "\xed\xa0\x80", "\xff" })
            if (world.createCharacter(account, invalid))
                throw std::runtime_error("Accepted invalid character name");
        if (world.createCharacter(account, std::string(maxCharacterNameBytes + 1, 'a'))
            || !world.characters(account).empty())
            throw std::runtime_error("Invalid character creation changed the roster");

        for (std::size_t i = 0; i < maxCharacters; ++i)
        {
            const auto* player = world.createCharacter(account, std::to_string(i));
            if (!player || world.createCharacter(account, "Already playing"))
                throw std::runtime_error("Incorrect character creation while playing");
            world.removePlayer(player->mActor.mId);
        }
        if (world.createCharacter(account, "Overflow"))
            throw std::runtime_error("Character limit exceeded");

        auto packet = makeCharacterList(world.characters(account));
        if (!readCharacterList(packet))
            throw std::runtime_error("Failed to read full character list");
        packet.pop_back();
        if (readCharacterList(packet))
            throw std::runtime_error("Accepted truncated character list");
    }

    void verifyCharacterSelection(const Network::Content::Config& config)
    {
        using namespace Network;
        const auto content = Content::loadWorld(config);
        const auto hello = makeHello(content.fingerprint(), AccountId::generate());
        WorldSave save{ "network-test-characters", config };
        Transport transport;
        std::optional<Server> server;
        server.emplace(transport, config.mPort, content, save);
        save.mConfig.mWorldId = server->worldId();

        const auto waitForChoice = [&](Client& client) {
            waitFor(
                transport, server,
                [&] {
                    client.poll();
                    if (client.connected() || client.assignment() || client.door() || !client.actors().empty())
                        throw std::runtime_error("Received world state before character selection");
                    return client.choosingCharacter();
                },
                "Missing character list or selection retry");
        };
        const auto waitForSpawn = [&](Client& client, int expectedX) {
            waitFor(
                transport, server, [&] { return admitted(client) && client.actors().contains(*client.actorId()); },
                "Missing character assignment or actor snapshot");
            const auto& actor = client.actors().at(*client.actorId());
            if (actor.mX != expectedX || actor.mY != 0 || actor.mMovementSequence != 0)
                throw std::runtime_error("Incorrect restored character position or input sequence");
            return client.assignment()->mCharacter;
        };

        Client first(transport, config.mPort, hello, true);
        waitForChoice(first);
        if (!first.characters().empty())
            throw std::runtime_error("New account received an unexpected character");
        Client duplicate(transport, config.mPort, hello);
        waitFor(
            transport, server, [&] { return closedWithReason(duplicate, "Account already connected"); },
            "Second client claimed an account during character selection");
        first.createCharacter("Fara");
        const auto fara = waitForSpawn(first, 0);
        first.send(makeMovement({ 7, MoveAxis::Positive, MoveAxis::Neutral }));
        waitFor(
            transport, server,
            [&] {
                first.poll();
                return first.actors().at(*first.actorId()).mX == 32;
            },
            "Character never moved");

        Client other(transport, config.mPort, makeHello(content.fingerprint(), AccountId::generate()), true);
        waitForChoice(other);
        if (!other.characters().empty())
            throw std::runtime_error("Another account's character was disclosed");
        other.selectCharacter(fara);
        waitForChoice(other);
        other.selectCharacter(CharacterId::generate());
        waitForChoice(other);
        other.createCharacter("Fara");
        if (waitForSpawn(other, 0) == fara)
            throw std::runtime_error("Two accounts share a character");

        server.reset();
        server.emplace(transport, config.mPort, content, save);
        Client second(transport, config.mPort, hello, true);
        waitForChoice(second);
        if (second.characters().size() != 1 || second.characters().front().mId != fara)
            throw std::runtime_error("Private character list did not survive restart");
        second.createCharacter("Fara");
        waitForChoice(second);
        second.createCharacter("Borin");
        const auto borin = waitForSpawn(second, 0);
        if (borin == fara)
            throw std::runtime_error("Character creation reused an ID");

        server.reset();
        server.emplace(transport, config.mPort, content, save);
        Client returning(transport, config.mPort, hello, true);
        waitForChoice(returning);
        const auto list = returning.characters();
        if (list.size() != 2 || list[0].mId != borin || list[0].mName != "Borin" || list[1].mId != fara
            || list[1].mName != "Fara")
            throw std::runtime_error("Saved roster or default character is incorrect");
        returning.selectCharacter(fara);
        if (waitForSpawn(returning, 32) != fara)
            throw std::runtime_error("Selected the wrong character");

        server.reset();
        server.emplace(transport, config.mPort, content, save);
        Client automatic(transport, config.mPort, hello);
        if (waitForSpawn(automatic, 32) != fara)
            throw std::runtime_error("Automatic admission did not resume the last character");
        std::cout << "Verified private character lists, selection, rejection, and persistent positions.\n";
    }

    void verifyCharacterMigration(const Network::WorldSave& save, Network::AccountId account,
        const Network::PlayerAssignment& assignment, Network::DoorState door)
    {
        using namespace Network;
        const auto directory = save.mUserData / "multiplayer" / "worlds" / assignment.mWorld.toString();
        // Recreate format 1 from this test's single-character dedicated world.
        Sqlite3::makeDb((directory / "world.sqlite3").string(), R"(
            DROP TABLE records;
            DROP TABLE namespaces;
            ALTER TABLE characters RENAME TO current;
            CREATE TABLE characters (account TEXT PRIMARY KEY NOT NULL, character TEXT UNIQUE NOT NULL);
            INSERT INTO characters SELECT account, character FROM current;
            DROP TABLE current;
            UPDATE world SET version = 1;
        )");

        auto world = Content::loadWorld(save.mConfig);
        {
            WorldStore store(save, world);
            const auto& roster = world.characters(account);
            if (roster.size() != 1 || roster.front().mId != assignment.mCharacter
                || roster.front().mName != defaultCharacterName || world.door() != door)
                throw std::runtime_error("Format 1 migration lost world or character data");
            if (!world.createCharacter(account, "New character"))
                throw std::runtime_error("Could not add a character after migration");
            store.saveRoster(world, account);
        }

        auto resumed = Content::loadWorld(save.mConfig);
        WorldStore store(save, resumed);
        const auto& roster = resumed.characters(account);
        if (roster.size() != 2 || roster.front().mName != "New character" || roster.back().mId != assignment.mCharacter)
            throw std::runtime_error("Migrated roster did not survive another restart");
    }

    void verifyScopedDataMigration(const Network::WorldSave& save, const Network::PlayerAssignment& assignment)
    {
        using namespace Persistence;
        const auto directory = save.mUserData / "multiplayer" / "worlds" / assignment.mWorld.toString();
        const auto path = directory / "world.sqlite3";
        const Schema game{ { Domain::Game, "test.game" }, 1 };
        const Key key{ Scope::CharacterWorld, assignment.mCharacter.toString(), "visited" };
        const Value value{ Value::Array{ Value{ true }, Value{ false } } };

        // Format 2 already has multi-character rosters, but no scoped records.
        Sqlite3::makeDb(path.string(), "DROP TABLE records; DROP TABLE namespaces; UPDATE world SET version = 2;");
        auto world = Network::Content::loadWorld(save.mConfig);
        {
            Network::WorldStore store(save, world);
            auto data = store.data();
            data.registerNamespace(game);
            data.write(game, key, value);
        }
        {
            Network::WorldStore store(save, world);
            if (store.data().read(game, key) != value)
                throw std::runtime_error("World restart lost scoped data");
        }

        // Corrupt a value in this disposable world. Resume must leave its good backup untouched.
        Sqlite3::makeDb(path.string(), "UPDATE records SET value = X'FF';");
        try
        {
            Network::WorldStore store(save, world);
        }
        catch (const std::runtime_error&)
        {
            auto previous = openDatabase(directory / "previous.sqlite3");
            if (Store(*previous).read(game, key) != value)
                throw std::runtime_error("Failed resume replaced the last valid backup");
            return;
        }
        throw std::runtime_error("World with malformed scoped records was admitted");
    }

    Network::PlayerAssignment verifyWorldPersistence(const Network::Content::Config& config)
    {
        using namespace Network;
        const std::filesystem::path dedicated = "network-test-dedicated";
        const std::filesystem::path embedded = "network-test-profile";
        const auto content = Content::loadWorld(config);
        const auto id = content.identity().mId;
        const auto relative = std::filesystem::path("multiplayer") / "worlds" / id.toString();
        WorldSave resume{ dedicated, config };
        resume.mConfig.mWorldId = id;

        Transport transport;
        std::optional<Server> server;
        server.emplace(transport, config.mPort, content, WorldSave{ dedicated, config });
        server.reset(); // No client has ever joined this world.

        const auto expectFailure = [](const WorldSave& save, WorldSession world) {
            try
            {
                WorldStore store(save, world);
            }
            catch (const std::exception&)
            {
                return;
            }
            throw std::runtime_error("Opened an incompatible, unavailable or busy world");
        };
        auto invalid = resume;
        invalid.mConfig.mWorldId = WorldId::generate();
        expectFailure(invalid, content);
        invalid = resume;
        invalid.mConfig.mCell = "Wrong interior";
        expectFailure(invalid, content);
        expectFailure(resume, Content::loadWorld(Content::readConfig("server-changed.cfg")));
        expectFailure(resume, Content::loadWorld(Content::readConfig("server-reordered.cfg")));

        server.emplace(transport, config.mPort, Content::loadWorld(config), resume);
        expectFailure(resume, content);
        const auto account = loadOrCreateAccountId(embedded);
        Client client(transport, config.mPort, makeHello(content.fingerprint(), account));
        waitFor(
            transport, server, [&] { return admitted(client) && client.door().has_value(); },
            "Could not join a world restored with zero players");
        const auto assignment = client.assignment();
        if (!assignment || assignment->mWorld != id || client.door() != content.door())
            throw std::runtime_error("Restored a different world");

        const DoorState opened{ content.door().mId, 1, true };
        client.send(makeActivation({ opened.mId, 0 }));
        waitFor(
            transport, server,
            [&] {
                client.poll();
                return client.door() == opened;
            },
            "Door did not open in the resumed world");
        server.reset();

        if (!std::filesystem::is_regular_file(dedicated / relative / "previous.sqlite3"))
            throw std::runtime_error("Missing backup of the previous world");
        std::filesystem::create_directories((embedded / relative).parent_path());
        std::filesystem::copy(dedicated / relative, embedded / relative, std::filesystem::copy_options::recursive);
        auto restored = Content::loadWorld(config);
        WorldStore store({ embedded, resume.mConfig }, restored);
        if (restored.characters(account).front().mId != assignment->mCharacter || !restored.players().empty()
            || restored.door() != opened)
            throw std::runtime_error("World transfer lost persistent state or restored live actors");
        verifyCharacterMigration(resume, account, *assignment, opened);
        verifyScopedDataMigration(resume, *assignment);
        return *assignment;
    }

    void verifyEmbeddedSession(const Network::Content::Config& config, const Network::PlayerAssignment& saved)
    {
        using Type = Network::Session::Event::Type;
        Network::Session session(config.mContent, "network-test-profile");
        const auto expect = [&](Type type) {
            const auto deadline = Clock::now() + std::chrono::seconds(4);
            while (Clock::now() < deadline)
            {
                if (const auto event = session.poll())
                {
                    if (event->mType != type || (type != Type::Connected && event->mReason.empty()))
                        throw std::runtime_error("Unexpected network event: " + event->mReason);
                    if (session.isConnecting() || session.assignment().has_value() != (type == Type::Connected)
                        || session.isConnected() != (type == Type::Connected)
                        || session.isHosting() != (type == Type::Connected))
                        throw std::runtime_error("Session state disagrees with the network event");
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            throw std::runtime_error("Timed out waiting for embedded session");
        };

        session.host(config.mPort, config.mCell, Network::WorldId::generate());
        expect(Type::ConnectionFailed);
        session.host(config.mPort, config.mCell, saved.mWorld);
        expect(Type::Connected);
        if (session.assignment()->mWorld != saved.mWorld || session.assignment()->mCharacter != saved.mCharacter)
            throw std::runtime_error("Embedded host did not restore the dedicated world's character");
        session.disconnect();
        expect(Type::Disconnected);

        session.host(config.mPort, "Missing cell");
        expect(Type::ConnectionFailed);
        session.host(config.mPort, config.mCell);
        if (!session.isConnecting() || session.poll())
            throw std::runtime_error("Expected pending world preparation");
        session.disconnect();
        expect(Type::Disconnected);

        // A cancelled scan must never create a listener, and a stopped host must release the port.
        for (int i = 0; i < 2; ++i)
        {
            session.host(config.mPort, config.mCell);
            expect(Type::Connected);
            session.disconnect();
            expect(Type::Disconnected);
            if (session.poll())
                throw std::runtime_error("Duplicate disconnect event");
        }
        std::cout << "Verified embedded hosting, cancellation, failure, and reconnect.\n";
    }

    void verifyRejected(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Network::ContentFingerprint fingerprint)
    {
        Client client(transport, port, Network::makeHello(fingerprint, Network::AccountId::generate()));
        waitFor(
            transport, server, [&] { return closedWithReason(client, "World content does not match the server"); },
            "Expected a content mismatch rejection");
    }

    void verifyDoor(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Client& first, Client& second, Network::WorldSession world)
    {
        const auto initial = world.door();
        std::size_t firstUpdates = 0;
        std::size_t secondUpdates = 0;
        const auto verifyBoth = [&](Network::DoorState expected) {
            waitFor(
                transport, server,
                [&] {
                    first.poll();
                    second.poll();
                    return first.doorUpdates() > firstUpdates && second.doorUpdates() > secondUpdates;
                },
                "Timed out waiting for both door snapshots");
            if (first.door() != expected || second.door() != expected)
                throw std::runtime_error("Door snapshots differ from the expected authoritative state");
            firstUpdates = first.doorUpdates();
            secondUpdates = second.doorUpdates();
        };

        verifyBoth(initial);
        const auto activation = Network::makeActivation({ initial.mId, initial.mRevision });
        first.send(activation);
        const Network::DoorState opened{ initial.mId, 1, true };
        verifyBoth(opened);

        first.send(activation);
        second.send(Network::makeActivation({ 0, opened.mRevision }));
        verifyBoth(opened);

        const auto competingActivation = Network::makeActivation({ opened.mId, opened.mRevision });
        first.send(competingActivation);
        second.send(competingActivation);
        const Network::DoorState closed{ opened.mId, 2, false };
        verifyBoth(closed);

        Client late(transport, port, Network::makeHello(world.fingerprint(), Network::AccountId::generate()));
        waitFor(
            transport, server, [&] { return admitted(late) && late.door() == closed; },
            "Late client did not receive the committed door state");
        auto wrongFingerprint = world.fingerprint();
        wrongFingerprint[0] ^= 1;
        verifyRejected(transport, server, port, wrongFingerprint);
        std::cout << "Door " << initial.mId
                  << " replicated to two clients, rejected stale and unknown requests, and resynced a late join.\n";
    }

    void verifyAdmission(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Network::ContentFingerprint fingerprint, Network::AccountId account, const Client& first, const Client& second)
    {
        const auto one = first.assignment();
        const auto two = second.assignment();
        if (!one || !two || one->mWorld != two->mWorld || one->mCharacter == two->mCharacter)
            throw std::runtime_error("Clients must receive distinct characters in the same world");

        auto hello = Network::makeHello(fingerprint, account);
        Client duplicate(transport, port, hello);
        waitFor(
            transport, server, [&] { return closedWithReason(duplicate, "Account already connected"); },
            "An active account was admitted twice");
        if (duplicate.connected())
            throw std::runtime_error("Duplicate account received a successful welcome");

        hello[Network::accountOffset + 8] = 0;
        Client invalid(transport, port, hello);
        waitFor(
            transport, server, [&] { return closedWithReason(invalid, "Invalid account ID"); },
            "Server accepted a malformed account");
    }

    void verifyMovement(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Client& first, Client& second, Network::ContentFingerprint fingerprint)
    {
        using Network::MoveAxis;
        waitFor(
            transport, server,
            [&] {
                first.poll();
                second.poll();
                return first.actorId() && second.actorId() && first.actors().size() == 2
                    && first.actors() == second.actors();
            },
            "Clients did not receive both player spawns");
        const auto firstId = *first.actorId();
        const auto secondId = *second.actorId();
        if (firstId == secondId)
            throw std::runtime_error("Players share an actor ID");

        const auto firstMove = Network::makeMovement({ 1, MoveAxis::Positive, MoveAxis::Neutral });
        first.send(firstMove);
        first.send(firstMove);
        second.send(Network::makeMovement({ 1, MoveAxis::Neutral, MoveAxis::Negative }));
        const auto expectBoth = [&](Network::ActorState firstState, Network::ActorState secondState,
                                    std::optional<Network::ActorId> removed = {}) {
            waitFor(
                transport, server,
                [&] {
                    first.poll();
                    second.poll();
                    return first.actors() == second.actors() && first.actors().at(firstId) == firstState
                        && first.actors().at(secondId) == secondState
                        && (!removed || !first.actors().contains(*removed));
                },
                "Clients disagree with the authoritative player positions");
        };
        expectBoth({ firstId, 32, 0, 1 }, { secondId, 0, -32, 1 });

        // A replay changes direction deliberately. Its sequence still makes it stale.
        first.send(Network::makeMovement({ 1, MoveAxis::Negative, MoveAxis::Neutral }));
        const auto replayWindow = Clock::now() + std::chrono::milliseconds(150);
        waitFor(
            transport, server,
            [&] {
                first.poll();
                second.poll();
                const Network::ActorState expected{ firstId, 32, 0, 1 };
                if (first.actors().at(firstId) != expected || second.actors().at(firstId) != expected)
                    throw std::runtime_error("A replay changed the player's position");
                return Clock::now() >= replayWindow;
            },
            "Could not verify replay handling");
        first.send(Network::makeMovement({ 2, MoveAxis::Positive, MoveAxis::Positive }));
        const Network::ActorState firstPosition{ firstId, 54, 22, 2 };
        const Network::ActorState secondPosition{ secondId, 0, -32, 1 };
        expectBoth(firstPosition, secondPosition);

        const auto hello = Network::makeHello(fingerprint, Network::AccountId::generate());
        Client late(transport, port, hello);
        waitFor(
            transport, server,
            [&] {
                late.poll();
                return late.actorId() && late.actors().size() == 3 && late.actors().at(firstId) == firstPosition
                    && late.actors().at(secondId) == secondPosition;
            },
            "Late client did not receive current actor positions");
        const auto lateId = *late.actorId();
        auto malformed = Network::makeMovement({ 1, MoveAxis::Neutral, MoveAxis::Neutral });
        malformed.back() = 3;
        late.send(malformed);
        waitFor(
            transport, server, [&] { return closedWithReason(late, "Unsupported world request"); },
            "Server accepted movement beyond the input range");
        expectBoth(firstPosition, secondPosition, lateId);
        Client returning(transport, port, hello);
        waitFor(transport, server, [&] { return admitted(returning); }, "A disconnected player could not return");
        const auto previous = late.assignment();
        const auto current = returning.assignment();
        if (!previous || !current || current->mWorld != previous->mWorld || current->mCharacter != previous->mCharacter
            || current->mActor == previous->mActor)
            throw std::runtime_error("Reconnecting must reuse the character with a new actor ID");
        std::cout << "Two clients agreed on authoritative movement, replay handling, and player lifecycle.\n";
    }
}

int main(int argc, char** argv)
{
    try
    {
        std::optional<Network::WorldSession> world;
        std::uint16_t port = 0;
        bool verifyManifest = false;
        if (argc == 2 && std::string_view(argv[1]) == "--world")
        {
            constexpr std::string_view cell = "Network Test Interior";
            const std::filesystem::path base = "content-match-base";
            const std::filesystem::path overlay = "content-match-overlay";
            std::filesystem::create_directories(base);
            std::filesystem::create_directories(overlay);
            writeWorldFixture(base / "world.esm", cell);
            writePlugin(base / "patch.esp", "Door override", base / "world.esm");
            writePlugin(base / "extra.esp", "Original");
            writePlugin(overlay / "extra.esp", "Modified plugin");
            constexpr std::string_view ordered = "content=world.esm\ncontent=patch.esp\ncontent=extra.esp\n";
            writeConfig("server-content.cfg", ordered);
            writeConfig("server-changed.cfg", ordered, true);
            writeConfig("server-reordered.cfg", "content=world.esm\ncontent=extra.esp\ncontent=patch.esp\n");
            const auto config = Network::Content::readConfig("server-content.cfg");
            world = Network::Content::loadWorld(config);
            if (world->door().mId != 0x01000009)
                throw std::runtime_error("Expected the addon's local door after its master-door override");
            verifyIdentityStorage(*world);
            verifyCharacterLimits(*world);
            verifyCharacterSelection(config);
            const auto saved = verifyWorldPersistence(config);
            verifyEmbeddedSession(config, saved);
            verifyMultiplayerScripts(config);
            port = config.mPort;
            verifyManifest = true;
        }
        else if (argc == 1)
        {
            port = 25566;
        }
        else if (argc == 2 || argc == 4)
        {
            const std::string_view input(argv[1]);
            const auto [end, error] = std::from_chars(input.data(), input.data() + input.size(), port);
            if (error != std::errc{} || end != input.data() + input.size() || port == 0)
                throw std::invalid_argument("Expected the port of a running openmw-server");
            if (argc == 4)
            {
                const auto config = std::string_view(argv[2]) == "--config"
                    ? Network::Content::readConfig(argv[3])
                    : Network::Content::Config{ { argv[2] }, argv[3] };
                world = Network::Content::loadWorld(config);
            }
        }
        else
            throw std::invalid_argument("Usage: openmw-server-test [--world | PORT [--config FILE | FILE CELL]]");

        Network::Transport transport;
        std::optional<Network::Server> server;
        if (argc == 1 || verifyManifest)
            server.emplace(transport, port, world);

        const auto fingerprint = world ? world->fingerprint() : Network::ContentFingerprint{};
        const auto firstAccount = Network::AccountId::generate();
        Client first(transport, port, Network::makeHello(fingerprint, firstAccount));
        Client second(transport, port, Network::makeHello(fingerprint, Network::AccountId::generate()));
        auto wrongVersion = Network::makeHello(fingerprint, Network::AccountId::generate());
        wrongVersion[5] ^= 1;
        Client incompatible(transport, port, wrongVersion);
        waitFor(transport, server, [&] { return admitted(first) && admitted(second); }, "Expected two welcomes");
        waitFor(
            transport, server, [&] { return closedWithReason(incompatible, "Expected a compatible OpenMW-Nox hello"); },
            "Expected protocol-version rejection");
        std::cout << "Two clients joined and the incompatible client was rejected.\n";
        if (verifyManifest)
        {
            const auto changed = Network::Content::readConfig("server-changed.cfg");
            const auto reordered = Network::Content::readConfig("server-reordered.cfg");
            verifyRejected(transport, server, port, Network::Content::fingerprint(changed.mContent));
            verifyRejected(transport, server, port, Network::Content::fingerprint(reordered.mContent));
            std::cout << "Rejected modified plugin bytes and reordered plugins.\n";
        }
        if (world)
        {
            verifyAdmission(transport, server, port, fingerprint, firstAccount, first, second);
            verifyDoor(transport, server, port, first, second, *world);
            verifyMovement(transport, server, port, first, second, world->fingerprint());
        }
        if (server)
        {
            server.reset();
            waitFor(
                transport, server, [&] { return closedWithReason(first, "Server stopped"); },
                "Client did not receive the server shutdown reason");
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
