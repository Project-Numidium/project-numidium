#include "server.hpp"

#include "actorprotocol.hpp"
#include "characterprotocol.hpp"
#include "doorprotocol.hpp"
#include "identityprotocol.hpp"
#include "protocol.hpp"
#include "scripting/runtime.hpp"

#include <array>
#include <chrono>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#include <steam/steamnetworkingsockets.h>

namespace Network
{
    namespace
    {
        struct ReceivedMessages
        {
            std::array<SteamNetworkingMessage_t*, 64> mMessages{};
            int mCount = 0;

            ~ReceivedMessages()
            {
                for (int i = 0; i < mCount; ++i)
                    mMessages[i]->Release();
            }
        };

        bool sTransportActive = false;
        constexpr std::size_t maxConnections = 32;
        constexpr auto handshakeTimeout = std::chrono::seconds(5);
        using Clock = std::chrono::steady_clock;

        constexpr int invalidHandshake = k_ESteamNetConnectionEnd_AppException_Min;
        constexpr int handshakeTimedOut = invalidHandshake + 1;
        constexpr int serverFull = invalidHandshake + 2;
        constexpr int invalidContent = invalidHandshake + 3;
        constexpr int invalidRequest = invalidHandshake + 4;
        constexpr int invalidAccount = invalidHandshake + 5;
    }

    Transport::Transport()
    {
        if (sTransportActive)
            throw std::logic_error("The network transport is already initialized");
        SteamNetworkingErrMsg error{};
        if (!GameNetworkingSockets_Init(nullptr, error))
            throw std::runtime_error(error);
        sTransportActive = true;
    }

    Transport::~Transport()
    {
        GameNetworkingSockets_Kill();
        sTransportActive = false;
    }

    void Transport::poll()
    {
        SteamNetworkingSockets()->RunCallbacks();
    }

    struct Server::Impl
    {
        struct Peer
        {
            // An empty deadline marks a peer that passed the protocol handshake.
            std::optional<Clock::time_point> mDeadline;
            std::optional<AccountId> mAccount;
            bool mActivationPending = false;
            std::optional<ActorId> mActor;
            std::optional<MovementIntent> mMovement;
        };

        Impl(std::uint16_t port, std::optional<WorldSession> world, const std::optional<WorldSave>& save)
            : mSockets(*SteamNetworkingSockets())
            , mWorld(std::move(world))
        {
            if (port == 0)
                throw std::invalid_argument("The server requires a nonzero port");

            SteamNetworkingIPAddr address;
            address.SetIPv4(0x7f000001, port);

            std::array<SteamNetworkingConfigValue_t, 2> options;
            options[0].SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,
                reinterpret_cast<void*>(&Impl::connectionChanged));
            // Standalone GNS requires this setting when opening an unauthenticated listener.
            // The address above limits this listener to the local machine.
            options[1].SetInt32(k_ESteamNetworkingConfig_IP_AllowWithoutAuth, 2);

            mListen = mSockets.CreateListenSocketIP(address, static_cast<int>(options.size()), options.data());
            if (mListen == k_HSteamListenSocket_Invalid)
                throw std::runtime_error("Could not listen on the requested loopback port");

            try
            {
                if (!mSockets.GetListenSocketAddress(mListen, &address))
                    throw std::runtime_error("Could not determine the listening address");
                mPort = address.m_port;
                mPollGroup = mSockets.CreatePollGroup();
                if (mPollGroup == k_HSteamNetPollGroup_Invalid)
                    throw std::runtime_error("Could not create the server receive queue");
                if (save && !mWorld)
                    throw std::invalid_argument("A saved world requires content");

                // Resume before script startup to expose the saved ID. For a new world, a failed
                // entry point should not leave an unusable save on disk.
                if (save && save->mConfig.mWorldId)
                    mStore.emplace(*save, *mWorld);
                if (mWorld)
                    mRuntime.emplace(mWorld->scripts(), mWorld->identity().mId);
                if (save && !save->mConfig.mWorldId)
                    mStore.emplace(*save, *mWorld);
                sListeners.emplace(mListen, this);
            }
            catch (...)
            {
                closeListener();
                throw;
            }
        }

        ~Impl()
        {
            sListeners.erase(mListen);
            if (mRuntime)
            {
                dispatchDepartures();
                for (const auto& [id, player] : mWorld->players())
                    mRuntime->playerLeft(player.mCharacter);
            }
            // Closing the listener alone leaves remote clients waiting for a timeout.
            for (const auto& peer : mPeers)
                mSockets.CloseConnection(peer.first, 0, "Server stopped", false);
            closeListener();
        }

        void closeListener()
        {
            mSockets.CloseListenSocket(mListen);
            if (mPollGroup != k_HSteamNetPollGroup_Invalid)
                mSockets.DestroyPollGroup(mPollGroup);
        }

        static void connectionChanged(SteamNetConnectionStatusChangedCallback_t* event)
        {
            const auto listener = sListeners.find(event->m_info.m_hListenSocket);
            if (listener != sListeners.end())
                listener->second->handleConnection(*event);
        }

        void handleConnection(const SteamNetConnectionStatusChangedCallback_t& event)
        {
            const auto connection = event.m_hConn;
            switch (event.m_info.m_eState)
            {
                case k_ESteamNetworkingConnectionState_Connecting:
                    if (mPeers.size() >= maxConnections)
                    {
                        mSockets.CloseConnection(connection, serverFull, "Server is full", false);
                        return;
                    }
                    if (mSockets.AcceptConnection(connection) != k_EResultOK
                        || !mSockets.SetConnectionPollGroup(connection, mPollGroup))
                    {
                        mSockets.CloseConnection(connection, 0, "Could not accept connection", false);
                        return;
                    }
                    mPeers.try_emplace(connection).first->second.mDeadline = Clock::now() + handshakeTimeout;
                    break;
                case k_ESteamNetworkingConnectionState_ClosedByPeer:
                case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
                    std::erase_if(mActivations, [&](const auto& request) { return request.first == connection; });
                    disconnect(connection, 0, nullptr);
                    break;
                default:
                    break;
            }
        }

        void dispatchDepartures()
        {
            for (const auto& character : mDepartures)
                mRuntime->playerLeft(character);
            mDepartures.clear();
        }

        void poll()
        {
            // Transport callbacks only queue departures. Run scripts on the session update.
            dispatchDepartures();

            const auto now = Clock::now();
            std::erase_if(mPeers, [&](const auto& peer) {
                if (!peer.second.mDeadline || *peer.second.mDeadline > now)
                    return false;
                mSockets.CloseConnection(peer.first, handshakeTimedOut, "Handshake timed out", false);
                return true;
            });

            ReceivedMessages batch;
            batch.mCount = mSockets.ReceiveMessagesOnPollGroup(
                mPollGroup, batch.mMessages.data(), static_cast<int>(batch.mMessages.size()));
            if (batch.mCount < 0)
                throw std::runtime_error("Could not read the server receive queue");
            for (int i = 0; i < batch.mCount; ++i)
            {
                auto* message = batch.mMessages[i];
                handleMessage(message->m_conn,
                    { static_cast<const std::uint8_t*>(message->m_pData),
                        static_cast<std::size_t>(message->m_cbSize) });
            }
        }

        void handleMessage(HSteamNetConnection connection, std::span<const std::uint8_t> bytes)
        {
            const auto peer = mPeers.find(connection);
            if (peer == mPeers.end())
                return;
            if (peer->second.mDeadline)
            {
                if (peer->second.mAccount)
                    chooseCharacter(connection, peer->second, bytes);
                else
                    admit(connection, peer->second, bytes);
                return;
            }
            if (const auto activation = readActivation(bytes); mWorld && activation)
            {
                if (!peer->second.mActivationPending && mActivations.size() < maxConnections)
                {
                    mActivations.emplace_back(connection, *activation);
                    peer->second.mActivationPending = true;
                }
                return;
            }
            if (const auto movement = readMovement(bytes); peer->second.mActor && movement)
            {
                auto& pending = peer->second.mMovement;
                if (!pending || movement->mSequence > pending->mSequence)
                    pending = movement;
                return;
            }
            disconnect(connection, invalidRequest, "Unsupported world request");
        }

        void admit(HSteamNetConnection connection, Peer& peer, std::span<const std::uint8_t> bytes)
        {
            if (!isPacket(bytes, MessageType::Hello, Hello{}.size()))
                return disconnect(connection, invalidHandshake, "Expected a compatible OpenMW-Nox hello");

            const auto expected = mWorld ? mWorld->fingerprint() : ContentFingerprint{};
            if (!matchesContent(bytes, expected))
                return disconnect(connection, invalidContent, "World content does not match the server");

            const auto account = AccountId::fromBytes(bytes.subspan(accountOffset));
            if (!account)
                return disconnect(connection, invalidAccount, "Invalid account ID");

            if (!mWorld)
            {
                if (send(connection, makePacket(MessageType::Welcome)))
                    peer.mDeadline.reset();
                else
                    disconnect(connection, 0, "Could not send welcome");
                return;
            }

            // Reserve this account before sending its private roster, even while choosing.
            if (std::ranges::any_of(mPeers, [&](const auto& entry) { return entry.second.mAccount == account; }))
                return disconnect(connection, invalidAccount, "Account already connected");

            peer.mAccount = account;
            peer.mDeadline = Clock::now() + std::chrono::minutes(2);
            if (!send(connection, makeCharacterList(mWorld->characters(*account))))
                disconnect(connection, 0, "Could not send character list");
        }

        void chooseCharacter(HSteamNetConnection connection, Peer& peer, std::span<const std::uint8_t> bytes)
        {
            const auto account = *peer.mAccount;
            const auto& roster = mWorld->characters(account);
            const auto previous = roster.empty() ? std::nullopt : std::optional(roster.front().mId);
            const ActivePlayer* player = nullptr;
            if (const auto id = readSelectCharacter(bytes))
                player = mWorld->selectCharacter(account, *id);
            else if (const auto name = readCreateCharacter(bytes))
                player = mWorld->createCharacter(account, *name);
            else
                return disconnect(connection, invalidRequest, "Expected character selection");

            if (!player)
            {
                if (!send(connection, makePacket(MessageType::CharacterRejected)))
                    disconnect(connection, 0, "Could not reject character selection");
                return;
            }

            if (mStore && previous != player->mCharacter)
                mStore->saveRoster(*mWorld, account);
            spawnPlayer(connection, peer, *player);
        }

        void spawnPlayer(HSteamNetConnection connection, Peer& peer, const ActivePlayer& player)
        {
            const auto actor = player.mActor.mId;
            peer.mActor = actor;
            const PlayerAssignment assignment{ mWorld->identity().mId, player.mCharacter, actor };
            if (!send(connection, makePlayerAssignment(assignment))
                || !send(connection, makeDoorSnapshot(mWorld->door()))
                || !std::ranges::all_of(mWorld->players(),
                    [&](const auto& entry) { return send(connection, makeActorSnapshot(entry.second.mActor)); }))
            {
                disconnect(connection, 0, "Could not send initial player state");
                return;
            }
            peer.mDeadline.reset();
            mRuntime->playerJoined(player.mCharacter);
            broadcast(makeActorSnapshot(player.mActor), connection);
        }

        void tick(double seconds)
        {
            for (const auto& [connection, activation] : mActivations)
            {
                const auto peer = mPeers.find(connection);
                if (peer == mPeers.end())
                    continue;
                peer->second.mActivationPending = false;
                if (mWorld->activate(activation))
                {
                    if (mStore)
                        mStore->updateDoor(mWorld->door());
                    broadcast(makeDoorSnapshot(mWorld->door()));
                }
                else if (!send(connection, makeDoorSnapshot(mWorld->door())))
                    disconnect(connection, 0, "Could not send current door state");
            }
            mActivations.clear();
            if (mWorld)
            {
                tickPlayers();
                mRuntime->step(seconds);
            }
        }

        void tickPlayers()
        {
            std::vector<ActorState> updates;
            for (auto& [connection, peer] : mPeers)
            {
                if (!peer.mMovement)
                    continue;
                if (const auto actor = mWorld->movePlayer(*peer.mActor, *peer.mMovement))
                    updates.push_back(*actor);
                peer.mMovement.reset();
            }
            if (mStore && !updates.empty())
                mStore->savePositions(*mWorld, updates);

            for (const auto& actor : updates)
            {
                if (mWorld->players().contains(actor.mId))
                    broadcast(makeActorSnapshot(actor));
            }
            while (!mRemovedActors.empty())
            {
                const auto actor = mRemovedActors.back();
                mRemovedActors.pop_back();
                broadcast(makeActorMessage(MessageType::ActorRemoved, actor));
            }
        }

        void broadcast(std::span<const std::uint8_t> bytes, HSteamNetConnection except = k_HSteamNetConnection_Invalid)
        {
            for (auto it = mPeers.begin(); it != mPeers.end();)
            {
                const auto& [connection, peer] = *it++;
                if (connection != except && !peer.mDeadline && !send(connection, bytes))
                    disconnect(connection, 0, "Could not send world update");
            }
        }

        bool send(HSteamNetConnection connection, std::span<const std::uint8_t> bytes)
        {
            return mSockets.SendMessageToConnection(connection, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                       k_nSteamNetworkingSend_Reliable, nullptr)
                == k_EResultOK;
        }

        void disconnect(HSteamNetConnection connection, int reason, const char* message)
        {
            mSockets.CloseConnection(connection, reason, message, false);
            if (auto peer = mPeers.extract(connection); peer && peer.mapped().mActor)
            {
                const auto actor = *peer.mapped().mActor;
                if (!peer.mapped().mDeadline)
                    mDepartures.push_back(mWorld->players().at(actor).mCharacter);
                mWorld->removePlayer(actor);
                mRemovedActors.push_back(actor);
            }
        }

        ISteamNetworkingSockets& mSockets;
        std::optional<WorldSession> mWorld;
        std::optional<WorldStore> mStore;
        std::optional<Scripting::Runtime> mRuntime;
        std::vector<CharacterId> mDepartures;
        HSteamListenSocket mListen = k_HSteamListenSocket_Invalid;
        HSteamNetPollGroup mPollGroup = k_HSteamNetPollGroup_Invalid;
        std::uint16_t mPort = 0;
        Clock::time_point mNextTick = Clock::now();
        std::unordered_map<HSteamNetConnection, Peer> mPeers;
        std::vector<std::pair<HSteamNetConnection, DoorActivation>> mActivations;
        std::vector<ActorId> mRemovedActors;
        static inline std::unordered_map<HSteamListenSocket, Impl*> sListeners;
    };

    Server::Server(Transport&, std::uint16_t port, std::optional<WorldSession> world, std::optional<WorldSave> save)
        : mImpl(std::make_unique<Impl>(port, std::move(world), save))
    {
    }

    Server::~Server() = default;

    std::uint16_t Server::port() const
    {
        return mImpl->mPort;
    }

    std::optional<WorldId> Server::worldId() const
    {
        if (!mImpl->mWorld)
            return {};
        return mImpl->mWorld->identity().mId;
    }

    void Server::poll()
    {
        mImpl->poll();
        if (const auto now = Clock::now(); now >= mImpl->mNextTick)
        {
            constexpr auto interval = std::chrono::milliseconds(50);
            mImpl->tick(std::chrono::duration<double>(interval).count());
            mImpl->mNextTick = now + interval;
        }
    }
}
