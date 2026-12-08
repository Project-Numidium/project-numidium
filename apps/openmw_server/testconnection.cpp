#include "content.hpp"

#include <charconv>
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

#include <steam/steamnetworkingsockets.h>

#include <components/esm3/esmwriter.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/network/actorprotocol.hpp>
#include <components/network/doorprotocol.hpp>
#include <components/network/protocol.hpp>
#include <components/network/server.hpp>

namespace
{
    using Clock = std::chrono::steady_clock;

    class Client
    {
    public:
        explicit Client(std::uint16_t port)
            : mSockets(*SteamNetworkingSockets())
        {
            SteamNetworkingIPAddr address;
            address.SetIPv4(0x7f000001, port);
            SteamNetworkingConfigValue_t option;
            option.SetInt32(k_ESteamNetworkingConfig_IPLocalHost_AllowWithoutAuth, 2);
            mConnection = mSockets.ConnectByIPAddress(address, 1, &option);
            if (mConnection == k_HSteamNetConnection_Invalid)
                throw std::runtime_error("Could not create a test client");
        }

        ~Client() { mSockets.CloseConnection(mConnection, 0, nullptr, false); }
        Client(const Client&) = delete;
        Client& operator=(const Client&) = delete;

        SteamNetConnectionInfo_t info() const
        {
            SteamNetConnectionInfo_t result{};
            if (!mSockets.GetConnectionInfo(mConnection, &result))
                throw std::runtime_error("Test client connection disappeared");
            return result;
        }

        void send(std::span<const std::uint8_t> packet)
        {
            if (mSockets.SendMessageToConnection(mConnection, packet.data(), static_cast<std::uint32_t>(packet.size()),
                    k_nSteamNetworkingSend_Reliable, nullptr)
                != k_EResultOK)
                throw std::runtime_error("Could not send test request");
        }

        bool receivedWelcome()
        {
            const auto bytes = receive();
            if (!bytes)
                return false;
            if (!Network::isPacket(*bytes, Network::MessageType::Welcome))
                throw std::runtime_error("Expected welcome");
            return true;
        }

        bool receivedDoor(Network::DoorState expected)
        {
            const auto bytes = receive();
            if (!bytes)
                return false;
            if (Network::readDoorSnapshot(*bytes) != expected)
                throw std::runtime_error("Door snapshot differs from the expected authoritative state");
            return true;
        }

        bool rejected(std::string_view reason) const
        {
            const auto status = info();
            if (status.m_eState != k_ESteamNetworkingConnectionState_ClosedByPeer)
                return false;
            if (status.m_szEndDebug != reason)
                throw std::runtime_error(status.m_szEndDebug);
            return true;
        }

        void pumpActors()
        {
            // Earlier door requests may have left a duplicate snapshot in the queue.
            while (receive())
            {
            }
        }

        std::optional<Network::ActorId> actorId() const { return mActorId; }
        const std::map<Network::ActorId, Network::ActorState>& actors() const { return mActors; }

    private:
        std::optional<std::vector<std::uint8_t>> receive()
        {
            while (true)
            {
                SteamNetworkingMessage_t* message = nullptr;
                const int count = mSockets.ReceiveMessagesOnConnection(mConnection, &message, 1);
                if (count < 0)
                    throw std::runtime_error("Could not receive server response");
                if (count == 0)
                    return {};
                const auto* data = static_cast<const std::uint8_t*>(message->m_pData);
                std::vector<std::uint8_t> bytes(data, data + message->m_cbSize);
                message->Release();
                if (const auto assigned = Network::readActorMessage(bytes, Network::MessageType::PlayerAssigned))
                    mActorId = assigned;
                else if (const auto actor = Network::readActorSnapshot(bytes))
                    mActors.insert_or_assign(actor->mId, *actor);
                else if (const auto removed = Network::readActorMessage(bytes, Network::MessageType::ActorRemoved))
                    mActors.erase(*removed);
                else
                    return bytes;
            }
        }

        ISteamNetworkingSockets& mSockets;
        HSteamNetConnection mConnection;
        std::optional<Network::ActorId> mActorId;
        std::map<Network::ActorId, Network::ActorState> mActors;
    };

    template <class Predicate>
    void waitFor(
        Network::Transport& transport, std::optional<Network::Server>& server, Predicate ready, const char* error)
    {
        const auto deadline = Clock::now() + std::chrono::seconds(4);
        do
        {
            transport.poll();
            if (server)
            {
                server->poll();
                server->tick();
            }
            if (ready())
                return;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } while (Clock::now() < deadline);
        throw std::runtime_error(error);
    }

    bool connected(const Client& client)
    {
        const auto info = client.info();
        if (info.m_eState == k_ESteamNetworkingConnectionState_ProblemDetectedLocally
            || info.m_eState == k_ESteamNetworkingConnectionState_ClosedByPeer)
            throw std::runtime_error(info.m_szEndDebug);
        return info.m_eState == k_ESteamNetworkingConnectionState_Connected;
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

    void verifyRejected(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Network::ContentFingerprint fingerprint)
    {
        Client client(port);
        waitFor(transport, server, [&] { return connected(client); }, "Could not connect mismatched client");
        client.send(Network::makeHello(fingerprint));
        waitFor(
            transport, server,
            [&] {
                if (client.receivedWelcome())
                    throw std::runtime_error("Mismatched content was admitted");
                return client.rejected("World content does not match the server");
            },
            "Expected a content mismatch rejection");
    }

    void verifyDoor(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Client& first, Client& second, Network::WorldSession world)
    {
        const auto initial = world.door();
        const auto verifyBoth = [&](Network::DoorState expected) {
            bool firstValid = false;
            bool secondValid = false;
            waitFor(
                transport, server,
                [&] {
                    firstValid = firstValid || first.receivedDoor(expected);
                    secondValid = secondValid || second.receivedDoor(expected);
                    return firstValid && secondValid;
                },
                "Timed out waiting for both door snapshots");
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

        Client late(port);
        Client mismatchedContent(port);
        waitFor(
            transport, server, [&] { return connected(late) && connected(mismatchedContent); },
            "Timed out connecting late clients");
        late.send(Network::makeHello(world.fingerprint()));
        auto wrongFingerprint = world.fingerprint();
        wrongFingerprint[0] ^= 1;
        mismatchedContent.send(Network::makeHello(wrongFingerprint));
        waitFor(transport, server, [&] { return late.receivedWelcome(); }, "Late client was not admitted");
        waitFor(
            transport, server, [&] { return late.receivedDoor(closed); },
            "Late client did not receive the committed door state");
        waitFor(
            transport, server, [&] { return mismatchedContent.rejected("World content does not match the server"); },
            "Expected a content mismatch rejection");
        std::cout << "Door " << initial.mId
                  << " replicated to two clients, rejected stale and unknown requests, and resynced a late join.\n";
    }

    void verifyMovement(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Client& first, Client& second, Network::ContentFingerprint fingerprint)
    {
        using Network::MoveAxis;
        waitFor(
            transport, server,
            [&] {
                first.pumpActors();
                second.pumpActors();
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
                    first.pumpActors();
                    second.pumpActors();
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
                first.pumpActors();
                second.pumpActors();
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

        Client late(port);
        waitFor(transport, server, [&] { return connected(late); }, "Could not connect late movement client");
        late.send(Network::makeHello(fingerprint));
        waitFor(transport, server, [&] { return late.receivedWelcome(); }, "Late movement client was not admitted");
        waitFor(
            transport, server,
            [&] {
                late.pumpActors();
                return late.actorId() && late.actors().size() == 3 && late.actors().at(firstId) == firstPosition
                    && late.actors().at(secondId) == secondPosition;
            },
            "Late client did not receive current actor positions");
        const auto lateId = *late.actorId();
        auto malformed = Network::makeMovement({ 1, MoveAxis::Neutral, MoveAxis::Neutral });
        malformed.back() = 3;
        late.send(malformed);
        waitFor(
            transport, server, [&] { return late.rejected("Unsupported world request"); },
            "Server accepted movement beyond the input range");
        expectBoth(firstPosition, secondPosition, lateId);
        std::cout << "Two clients agreed on authoritative movement, replay handling, and player lifecycle.\n";
    }
}

int main(int argc, char** argv)
{
    try
    {
        Network::Transport transport;
        std::optional<Network::Server> server;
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
            const auto config = ServerContent::readConfig("server-content.cfg");
            world = ServerContent::loadWorld(config);
            if (world->door().mId != 0x01000009)
                throw std::runtime_error("Expected the addon's local door after its master-door override");
            server.emplace(transport, config.mPort, world);
            port = server->port();
            verifyManifest = true;
        }
        else if (argc == 1)
        {
            server.emplace(transport, 25566);
            port = server->port();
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
                    ? ServerContent::readConfig(argv[3])
                    : ServerContent::Config{ { argv[2] }, argv[3] };
                world = ServerContent::loadWorld(config);
            }
        }
        else
            throw std::invalid_argument("Usage: openmw-server-test [--world | PORT [--config FILE | FILE CELL]]");

        Client first(port);
        Client second(port);
        Client incompatible(port);
        waitFor(
            transport, server, [&] { return connected(first) && connected(second) && connected(incompatible); },
            "Timed out connecting three clients");

        const auto hello = Network::makeHello(world ? world->fingerprint() : Network::ContentFingerprint{});
        first.send(hello);
        second.send(hello);
        auto wrongVersion = hello;
        wrongVersion[5] ^= 1;
        incompatible.send(wrongVersion);

        bool firstWelcomed = false;
        bool secondWelcomed = false;
        waitFor(
            transport, server,
            [&] {
                firstWelcomed = firstWelcomed || first.receivedWelcome();
                secondWelcomed = secondWelcomed || second.receivedWelcome();
                return firstWelcomed && secondWelcomed
                    && incompatible.rejected("Expected a compatible OpenMW-Nox hello");
            },
            "Expected two welcomes and a protocol-version rejection");
        std::cout << "Two clients joined and the incompatible client was rejected.\n";
        if (verifyManifest)
        {
            const auto changed = ServerContent::readConfig("server-changed.cfg");
            const auto reordered = ServerContent::readConfig("server-reordered.cfg");
            verifyRejected(transport, server, port, ServerContent::fingerprint(changed.mContent));
            verifyRejected(transport, server, port, ServerContent::fingerprint(reordered.mContent));
            std::cout << "Rejected modified plugin bytes and reordered plugins.\n";
        }
        if (world)
        {
            verifyDoor(transport, server, port, first, second, *world);
            verifyMovement(transport, server, port, first, second, world->fingerprint());
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
