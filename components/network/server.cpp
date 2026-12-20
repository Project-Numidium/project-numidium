#include "server.hpp"
#include "endpoint.hpp"
#include "securechannel.hpp"
#include <components/debug/debuglog.hpp>

#include "actorprotocol.hpp"
#include "characterprotocol.hpp"
#include "identityprotocol.hpp"
#include "interactionprotocol.hpp"
#include "combatprotocol.hpp"
#include "inventoryprotocol.hpp"
#include "inventorysave.hpp"
#include "movementtick.hpp"
#include "protocol.hpp"
#include "sessionscripts.hpp"
#include "worldprotocol.hpp"
#include <components/luav2/inventory.hpp>
#include <utility>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <deque>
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
            std::unique_ptr<SecureChannel> mChannel;
            Clock::time_point mWindowStart = Clock::now();
            unsigned mWindowPackets = 0;

            bool mPortable = false;
            bool mLeaving = false;

            bool allowPacket(std::size_t size)
            {
                const auto now = Clock::now();
                if (now - mWindowStart >= std::chrono::seconds(1))
                {
                    mWindowStart = now;
                    mWindowPackets = 0;
                }
                // Allow TLS handshakes and bursts of inputs after a network stall.
                return size <= (mDeadline && mAccount ? maxCharacterBytes + 4096 : 16384) && ++mWindowPackets <= 256;
            }

            bool mLocalHost = false;
            std::function<void(std::uint32_t)> mLocalTravelStarting;
            bool mActivationPending = false;
            std::optional<LuaV2::InteractionChoice> mChoice;
            std::uint32_t mLastActivation = 0;
            std::optional<ActorId> mActor;
            MovementQueue mMovement;
            std::uint32_t mLastCombat = 0;
            std::deque<LuaV2::CombatRequest> mCombat;
            std::vector<std::string> mSpells;
            bool mBookSent = false;
            std::uint32_t mLastInventory = 0;
            std::deque<LuaV2::InventoryRequest> mInventory;
            // Only states actually sent to this peer can be referenced or used as delta baselines.
            std::map<std::string, LuaV2::ObjectState> mBaseline;
            unsigned mEventsThisTick = 0;
            std::set<std::string> mRecords;
            std::set<std::string> mSuppressed;
            std::string mRegion;
            std::set<std::string> mReplicatedCells;
        };

        Impl(std::uint16_t port, std::optional<WorldSession> world, const std::optional<WorldSave>& save,
            bool singlePlayer, const std::string& bindAddress)
            : mSockets(*SteamNetworkingSockets())
            , mWorld(std::move(world))
            , mSinglePlayer(singlePlayer)
            , mUserData(save ? save->mUserData : std::filesystem::path{})
        {
            if (!singlePlayer)
            {
                if (port == 0)
                    throw std::invalid_argument("The server requires a nonzero port");

                const auto address = parseEndpoint(bindAddress, port, true);
                if (!address.IsLocalHost())
                    mCredentials.emplace();

                std::array<SteamNetworkingConfigValue_t, 2> options;
                options[0].SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged,
                    reinterpret_cast<void*>(&Impl::connectionChanged));
                // Standalone GNS has no Steam identity provider. TLS authenticates public connections.
                options[1].SetInt32(k_ESteamNetworkingConfig_IP_AllowWithoutAuth, 2);

                mListen = mSockets.CreateListenSocketIP(address, static_cast<int>(options.size()), options.data());
                if (mListen == k_HSteamListenSocket_Invalid)
                    throw std::runtime_error("Could not listen on the requested address and port");
            }
            try
            {
                mPort = port;
                mPollGroup = mSockets.CreatePollGroup();
                if (mPollGroup == k_HSteamNetPollGroup_Invalid)
                    throw std::runtime_error("Could not create the server receive queue");
                if (save && !mWorld)
                    throw std::invalid_argument("A saved world requires content");

                // Resume before script startup to expose the saved ID. For a new world, a failed
                // entry point should not leave an unusable save on disk.
                if (save && save->mConfig.mWorldId)
                    mStore.emplace(*save, *mWorld, singlePlayer);
                if (mWorld)
                {
                    mWorld->startObjects();
                    mWorld->graph()->mPortableCharacters = save && save->mConfig.mPortableCharacters;
                    mWorld->graph()->mNewGame = save && save->mInitializeCharacter;
                    if (mStore)
                        restoreInventories(mStore->data(), *mWorld);
                    mRuntime.emplace(*mWorld, singlePlayer ? SessionMode::Private : SessionMode::Multiplayer);
                    mWorld->prepareSpawn(mRuntime->movement());
                }
                if (save && !save->mConfig.mWorldId)
                {
                    mStore.emplace(*save, *mWorld, singlePlayer);
                    restoreInventories(mStore->data(), *mWorld);
                }
                if (!singlePlayer)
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
                for (const auto& [connection, peer] : mPeers)
                    saveDepartingPlayer(connection, peer);
                dispatchDepartures();
                for (const auto& [id, player] : mWorld->players())
                {
                    mWorld->inventory().leave("actor:" + std::to_string(id));
                    mWorld->graph()->removePlayer("player:" + std::to_string(id));
                    mRuntime->playerLeft(player.mCharacter);
                }
            }
            // Closing the listener alone leaves remote clients waiting for a timeout.
            for (const auto& peer : mPeers)
                mSockets.CloseConnection(peer.first, 0, "Server stopped", false);
            closeListener();
        }

        void closeListener()
        {
            if (mListen != k_HSteamListenSocket_Invalid)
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
                    if (!mCredentials && !event.m_info.m_addrRemote.IsLocalHost())
                    {
                        mSockets.CloseConnection(connection, invalidAccount, "Local connections only", false);
                        return;
                    }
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
                    try
                    {
                        auto& peer = mPeers.try_emplace(connection).first->second;
                        peer.mDeadline = Clock::now() + handshakeTimeout;
                        if (mCredentials)
                            peer.mChannel = std::make_unique<SecureChannel>(*mCredentials);
                    }
                    catch (const SecurityError&)
                    {
                        disconnect(connection, invalidHandshake, "Could not initialize TLS");
                    }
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
                const auto connection = message->m_conn;
                const auto it = mPeers.find(connection);
                if (it == mPeers.end())
                    continue;
                const std::span bytes(static_cast<const std::uint8_t*>(message->m_pData),
                    static_cast<std::size_t>(message->m_cbSize));
                if (auto& channel = it->second.mChannel)
                {
                    if (!it->second.allowPacket(bytes.size()))
                    {
                        disconnect(connection, invalidRequest, "Exceeded connection limits");
                        continue;
                    }
                    try
                    {
                        const auto data = channel->receive(bytes);
                        const auto output = channel->takeOutput();
                        if (!output.empty() && !sendRaw(connection, output))
                            disconnect(connection, invalidHandshake, "TLS negotiation failed");
                        else if (!data.empty())
                            handleMessage(connection, data);
                    }
                    catch (const SecurityError&)
                    {
                        disconnect(connection, invalidHandshake, "TLS authentication failed");
                    }
                }
                else
                    handleMessage(connection, bytes);
            }
        }

        void handleMessage(HSteamNetConnection connection, std::span<const std::uint8_t> bytes)
        {
            const auto peer = mPeers.find(connection);
            if (peer == mPeers.end())
                return;
            if (peer->second.mLeaving)
                return;
            if (peer->second.mDeadline)
            {
                if (peer->second.mAccount)
                    chooseCharacter(connection, peer->second, bytes);
                else
                    admit(connection, peer->second, bytes);
                return;
            }
            if (peer->second.mPortable && !peer->second.mLocalHost && isPacket(bytes, MessageType::Leave))
            {
                // Retire the actor immediately. Keep the connection briefly for the final reliable response.
                auto& leaving = peer->second;
                leaving.mLeaving = true;
                depart(connection, leaving);
                leaving.mDeadline = Clock::now() + handshakeTimeout;
                return;
            }
            if (mWorld && peer->second.mActor && isPacket(bytes, MessageType::SpeechFinished, headerSize + sizeof(std::uint32_t)))
            {
                mWorld->finishSpeech(*peer->second.mActor, readUnsigned<std::uint32_t>(bytes.data() + headerSize));
                return;
            }
            if (auto event = readRemoteEvent(bytes); mWorld && event && peer->second.mActor)
            {
                auto& source = peer->second;
                if (++source.mEventsThisTick > 16 || !knowsArguments(source, *event))
                    return;
                event->mPlayer = "player:" + std::to_string(*source.mActor);
                mWorld->graph()->deliver(*event);
                return;
            }
            if (const auto choice = readChoice(bytes); mWorld && choice)
            {
                if (peer->second.mActor)
                {
                    const auto player = mWorld->graph()->find("player:" + std::to_string(*peer->second.mActor));
                    if (player && player->mState.mInteraction && choice->mRevision == player->mState.mInteraction->mRevision)
                        peer->second.mChoice = *choice;
                }
                return;
            }
            if (const auto input = readCombatRequest(bytes); mWorld && input)
            {
                auto& player = peer->second;
                if (input->mSequence > player.mLastCombat)
                {
                    player.mLastCombat = input->mSequence;
                    // A quick tap can arrive in one tick. Always leave room to end a held attack.
                    if (player.mCombat.size() < 16)
                        player.mCombat.push_back(*input);
                    else if (input->mAction == LuaV2::CombatAction::CancelAttack
                        || input->mAction == LuaV2::CombatAction::ReleaseAttack)
                        player.mCombat.back() = *input;
                }
                return;
            }
            if (const auto input = readInventoryRequest(bytes); mWorld && input)
            {
                auto& player = peer->second;
                if (input->mSequence <= player.mLastInventory || player.mInventory.size() >= 16)
                {
                    player.mLastInventory = std::max(input->mSequence, player.mLastInventory);
                    if (!send(connection, makeInventoryResult({ input->mSequence, false })))
                        disconnect(connection, 0, "Could not reject inventory request");
                    return;
                }
                player.mLastInventory = input->mSequence;
                player.mInventory.push_back(*input);
                return;
            }
            if (const auto activation = readActivation(bytes); mWorld && activation)
            {
                auto& player = peer->second;
                if (activation->mSequence <= player.mLastActivation || player.mActivationPending
                    || mActivations.size() >= maxConnections)
                {
                    const auto reason = activation->mSequence <= player.mLastActivation
                        ? LuaV2::ActivationFailure::Stale : LuaV2::ActivationFailure::Busy;
                    player.mLastActivation = std::max(player.mLastActivation, activation->mSequence);
                    replyActivation(connection, *activation, reason);
                    return;
                }
                player.mLastActivation = activation->mSequence;
                player.mActivationPending = true;
                mActivations.emplace_back(connection, *activation);
                return;
            }
            if (const auto movement = readMovement(bytes); peer->second.mActor && movement)
            {
                peer->second.mMovement.push(*movement);
                return;
            }
            disconnect(connection, invalidRequest, "Unsupported world request");
        }

        void admit(HSteamNetConnection connection, Peer& peer, std::span<const std::uint8_t> bytes)
        {
            if (!isPacket(bytes, MessageType::Hello, Hello{}.size()))
                return disconnect(connection, invalidHandshake, "Expected a compatible Project Numidium hello");

            const auto expected = mWorld ? mWorld->fingerprint() : ContentFingerprint{};
            if (!matchesContent(bytes, expected))
                return disconnect(connection, invalidContent, "World content does not match the server");

            const auto proof = bytes.subspan(accountOffset);
            const auto account = peer.mChannel ? peer.mChannel->authenticate(proof) : AccountId::fromBytes(proof);
            if (peer.mChannel && !account)
                return disconnect(connection, invalidAccount, "Invalid server invite");
            if (!account || (!peer.mChannel && account->bytes()[6] >> 4 != 4))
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
            if (mStore && (peer.mLocalHost || mWorld->graph()->mPortableCharacters))
            {
                if (!send(connection, makePacket(MessageType::CharacterPolicy)))
                    return disconnect(connection, 0, "Could not send character policy");
            }
            if (!send(connection, makeCharacterList(mWorld->characters(*account), mStore ? mStore->name() : std::string{})))
                disconnect(connection, 0, "Could not send character list");
        }

        void chooseCharacter(HSteamNetConnection connection, Peer& peer, std::span<const std::uint8_t> bytes)
        {
            const auto account = *peer.mAccount;
            const auto& roster = mWorld->characters(account);
            const auto previous = roster.empty() ? std::nullopt : std::optional(roster.front().mId);
            // Reserve room beside admitted actors before placing another character.
            try
            {
                mWorld->prepareSpawn(mRuntime->movement());
            }
            catch (const std::exception& e)
            {
                return disconnect(connection, invalidRequest, e.what());
            }
            Sqlite3::Db imported;
            const ActivePlayer* player = nullptr;
            if (bytes.size() > headerSize + uuidSize && isPacket(bytes.first(headerSize), MessageType::PortableCharacter))
            {
                const auto id = CharacterId::fromBytes(bytes.subspan(headerSize, uuidSize));
                const auto data = std::as_bytes(bytes.subspan(headerSize + uuidSize));
                if (!id || !mStore || (!peer.mLocalHost && !mWorld->graph()->mPortableCharacters)
                    || !mWorld->canAdmit(account, *id) || data.size() > maxCharacterBytes)
                    return disconnect(connection, invalidRequest, "Portable character not permitted");
                try
                {
                    const auto payload = Persistence::deserialize(data);
                    const auto& fields = std::get<Persistence::Value::Map>(payload.mData);
                    auto name = std::get<std::string>(fields.at("name").mData);
                    if (std::ranges::find(roster, name, &Character::mName) != roster.end())
                        name = id->toString();
                    // A portable import must not change the on-disk profile before admission or a save.
                    if (!mSinglePlayer)
                        imported = Sqlite3::makeDb(":memory:", "PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON;");
                    importCharacter(mStore->data(), *mWorld, { *id, name, { data.begin(), data.end() } }, imported.get());
                    player = mWorld->selectCharacter(account, *id);
                    if (!player)
                        player = mWorld->createCharacter(account, name, *id);
                    peer.mPortable = player != nullptr;
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Warning) << "Character admission: " << e.what();
                    return disconnect(connection, invalidRequest, "Invalid or incompatible character");
                }
            }
            else if (const auto id = readSelectCharacter(bytes))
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

            if (mSinglePlayer && mStore && previous != player->mCharacter)
                mStore->saveRoster(*mWorld, account);
            spawnPlayer(connection, peer, *player, imported.get());
        }

        void spawnPlayer(HSteamNetConnection connection, Peer& peer, const ActivePlayer& player, sqlite3* imported)
        {
            const auto actor = player.mActor.mId;
            peer.mActor = actor;
            const PlayerAssignment assignment{ mWorld->identity().mId, player.mCharacter, actor };
            mWorld->addPlayer(player, !mStore);
            if (peer.mLocalHost)
                mWorld->graph()->setAttribute(mWorld->graph()->find("player:" + std::to_string(actor)), "SessionHost", true, true);
            if (mStore && !restoreCharacterInventory(
                    imported ? Persistence::Store(*imported) : mStore->data(), *mWorld, player))
                mWorld->inventory().addActor("actor:" + std::to_string(actor), "record:player", true);
            mRuntime->initializePlayer(player.mCharacter);
            peer.mRegion = mWorld->identity().mPositions.at(player.mCharacter).mCell;
            peer.mReplicatedCells = mWorld->replicationRegion(peer.mRegion);
            mWorld->graph()->mUpdateRegions();
            // Run admission rules before building the first snapshot, including for existing peers.
            mRuntime->playerJoined(player.mCharacter);
            publishChanges();
            const auto viewer = player.mCharacter.toString();
            if (!send(connection, makePlayerAssignment(assignment))
                || !send(connection, makeCellRegion(peer.mReplicatedCells))
                || !std::ranges::all_of(mWorld->graph()->objects(),
                    [&](const auto& entry) {
                        return publishObject(connection, peer, entry.second->mState, false, viewer);
                    })
                || !send(connection, makePacket(MessageType::SnapshotEnd)))
            {
                disconnect(connection, 0, "Could not send initial player state");
                return;
            }
            peer.mDeadline.reset();
            publishEvents();
        }

        void replyActivation(
            HSteamNetConnection connection, const ActivationRequest& request, LuaV2::ActivationFailure reason)
        {
            if (!send(connection, makeActivationResult({ request.mTarget, request.mSequence, LuaV2::ActivationDecision::Reject, reason })))
                disconnect(connection, 0, "Could not send activation result");
        }

        using ActivationReplies = std::vector<std::pair<HSteamNetConnection, ActivationResult>>;

        void processActivations(ActivationReplies& replies)
        {
            std::vector<std::pair<HSteamNetConnection, ActivationRequest>> waiting;
            for (const auto& [connection, activation] : mActivations)
            {
                const auto peer = mPeers.find(connection);
                if (peer == mPeers.end() || !peer->second.mActor || !peer->second.mActivationPending)
                    continue;
                if (peer->second.mMovement.pending(activation.mFocus.mMovement))
                {
                    waiting.emplace_back(connection, activation);
                    continue;
                }
                peer->second.mActivationPending = false;
                const auto beforeTravel = [&] {
                    // A loopback packet would wait for this very tick to finish loading.
                    if (peer->second.mLocalTravelStarting)
                        peer->second.mLocalTravelStarting(activation.mSequence);
                    else if (send(connection, makeTravelStarting(activation.mSequence)))
                        mSockets.FlushMessagesOnConnection(connection);
                };
                ActivationResult reply{ activation.mTarget, activation.mSequence };
                reply.mDecision = mWorld->activate(*peer->second.mActor, activation, mRuntime->activation(),
                    beforeTravel, &reply.mFailure);
                replies.emplace_back(connection, reply);
            }
            mActivations.swap(waiting);
        }

        void tick(double seconds, bool paused)
        {
            ActivationReplies replies;
            if (mWorld)
            {
                if (!paused)
                    processActivations(replies);
                mWorld->inventory().checkAccess();
                std::vector<std::pair<HSteamNetConnection, LuaV2::InventoryResult>> results;
                for (auto& [connection, peer] : mPeers)
                {
                    if (peer.mActor)
                        mWorld->updateInteraction(*peer.mActor, std::exchange(peer.mChoice, std::nullopt));
                    if (!paused && peer.mActor && !peer.mCombat.empty())
                    {
                        auto graph = mWorld->graph();
                        const auto actor = graph->find("actor:" + std::to_string(*peer.mActor));
                        if (actor)
                            for (auto& request : peer.mCombat)
                                graph->mCombatInputs.emplace_back(actor, std::move(request));
                        peer.mCombat.clear();
                    }
                    if (!peer.mActor || peer.mInventory.empty()
                        || (!paused && peer.mMovement.pending(peer.mInventory.front().mFocus.mMovement)))
                        continue;
                    const auto request = std::move(peer.mInventory.front());
                    peer.mInventory.pop_front();
                    const bool applied
                        = mWorld->inventory().execute("actor:" + std::to_string(*peer.mActor), request, false);
                    results.emplace_back(connection, LuaV2::InventoryResult{ request.mSequence, applied });
                }
                // Inventory and dialogue replies must reach the client even while the world is frozen.
                if (paused)
                    mRuntime->dispatchWorldEvents();
                else
                    mRuntime->step(seconds);
                // Coalesce ordinary world deltas. Ordered action replies must follow their state changes.
                if (!paused)
                    mSnapshotStep = (mSnapshotStep + 1) % stepsPerSnapshot;
                if (!paused && mSnapshotStep && replies.empty() && results.empty()
                    && mWorld->graph()->mOutgoingTransactions.empty())
                    return;

                // Deliver to observers in the source cell before a portal replaces their snapshot.
                publishActivations();
                auto transactions = std::exchange(mWorld->graph()->mOutgoingTransactions, {});
                // A picked up placement is visible before the delta, a dropped placement only afterwards.
                publishTransactions(transactions, true);
                publishChanges();
                publishTransactions(transactions, false);
                // The client holds input for a portal until its reply. Send the destination first,
                // including the new player transform, even when the snapshot spans several frames.
                for (const auto& [connection, reply] : replies)
                    if (mPeers.contains(connection) && !send(connection, makeActivationResult(reply)))
                        disconnect(connection, 0, "Could not send activation result");
                publishEvents();
                for (const auto& [connection, result] : results)
                    if (mPeers.contains(connection) && !send(connection, makeInventoryResult(result)))
                        disconnect(connection, 0, "Could not send inventory result");
            }
        }

        bool knowsArguments(const Peer& peer, const LuaV2::RemoteMessage& event) const
        {
            for (const auto& arg : event.mArguments)
                if (const auto* ref = std::get_if<LuaV2::EventObject>(&arg))
                    if (!peer.mBaseline.contains(ref->mId) && !peer.mRecords.contains(ref->mId))
                    {
                        const auto record = mWorld ? mWorld->graph()->resolve(ref->mId) : nullptr;
                        if (!record || !record->mDefinition || record->mState.mRecordData)
                            return false;
                    }
            return true;
        }

        void publishActivations()
        {
            auto& world = *mWorld->graph();
            for (const auto& event : std::exchange(world.mOutgoingActivations, {}))
            {
                const auto target = world.find(event.mTarget);
                if (!target)
                    continue;
                const auto packet = makeActivated(event);
                for (auto it = mPeers.begin(); it != mPeers.end();)
                {
                    auto& [connection, peer] = *it++;
                    if (peer.mDeadline || !peer.mActor || !peer.mBaseline.contains(event.mTarget)
                        || (!event.mActor.empty() && !peer.mBaseline.contains(event.mActor)))
                        continue;
                    const auto viewer = world.find("player:" + std::to_string(*peer.mActor));
                    if (world.mReplication.visible(target->mState, viewer, &peer.mReplicatedCells)
                        && !send(connection, packet))
                        disconnect(connection, 0, "Could not deliver activation");
                }
            }
        }

        void publishTransactions(const std::vector<LuaV2::InventoryTransaction>& events, bool beforeChanges)
        {
            for (const auto& event : events)
            {
                const bool pickup = event.mAction == LuaV2::InventoryAction::Pickup;
                if (beforeChanges && !pickup)
                    continue;

                for (auto it = mPeers.begin(); it != mPeers.end();)
                {
                    auto& [connection, peer] = *it++;
                    if (peer.mDeadline || !peer.mActor || !peer.mBaseline.contains(event.mActor))
                        continue;
                    const bool own = event.mActor == "actor:" + std::to_string(*peer.mActor);
                    if (own && beforeChanges)
                        continue;
                    if (!own)
                    {
                        // Never expose carried stacks or interactions with private containers.
                        if (beforeChanges != pickup || event.mPlacement.empty())
                            continue;
                        const auto placement = peer.mBaseline.find(event.mPlacement);
                        if (placement == peer.mBaseline.end() || !placement->second.mParent.starts_with("cell:")
                            || placement->second.mRecord != event.mItems.front().mRecord)
                            continue;
                    }
                    if (!send(connection, makeInventoryTransaction(event, own)))
                        disconnect(connection, 0, "Could not deliver inventory transaction");
                }
            }
        }

        void publishEvents()
        {
            auto events = std::exchange(mWorld->graph()->mReplication.mOutgoing, {});
            for (auto it = mPeers.begin(); it != mPeers.end();)
            {
                auto& [connection, peer] = *it++;
                peer.mEventsThisTick = 0;
                if (peer.mDeadline || !peer.mActor)
                    continue;
                const auto recipient = "player:" + std::to_string(*peer.mActor);
                for (const auto& event : events)
                {
                    if (!event.mPlayer.empty() && event.mPlayer != recipient)
                        continue;
                    const auto viewer = mWorld->players().at(*peer.mActor).mCharacter.toString();
                    for (const auto& argument : event.mArguments)
                        if (const auto* ref = std::get_if<LuaV2::EventObject>(&argument))
                            publishDefinition(connection, peer, ref->mId, viewer);
                    if (!knowsArguments(peer, event))
                        continue;
                    if (!send(connection, makeRemoteEvent(event)))
                    {
                        disconnect(connection, 0, "Could not deliver event");
                        break;
                    }
                }
            }
        }

        bool publishDefinition(HSteamNetConnection connection, Peer& peer, const std::string& key, const std::string& viewer)
        {
            const auto& records = mWorld->graph()->mDynamicRecords;
            const auto it = records.find(key);
            if (it == records.end() || peer.mBaseline.contains(key))
                return true;
            return publishObject(connection, peer, it->second->mState, false, viewer, true);
        }

        bool publishObject(HSteamNetConnection connection, Peer& peer, const LuaV2::ObjectState& object, bool removed,
            const std::string& viewer, bool required = false)
        {
            using LuaV2::Kind;
            if (object.mKind == Kind::Record)
            {
                if (!object.mRecordData && mWorld->inventory().isItemRecord(object.mId))
                    return true;
                // Immutable recipes are private until the viewer learns the spell, sees the item, or receives a reference.
                if (object.mRecordData && !object.mRecordData->mMutable && !required && !removed)
                    return true;
            }
            const auto& graph = *mWorld->graph();
            const auto player = graph.find("player:" + std::to_string(*peer.mActor));
            const auto known = peer.mBaseline.find(object.mId);
            if (removed || !graph.mReplication.visible(object, player, &peer.mReplicatedCells)
                || !mWorld->inventory().canSee(player->mState.mActor, object))
            {
                const bool suppress = !removed && object.mNetworkId && object.mNetworkId < 0xff000000u
                    && (object.mKind == Kind::Door || object.mKind == Kind::Container || object.mKind == Kind::Activator)
                    && peer.mReplicatedCells.contains(object.mParent) && object.mId == std::to_string(object.mNetworkId);
                if (known == peer.mBaseline.end() && (!suppress || peer.mSuppressed.contains(object.mId)))
                    return true;
                if (suppress)
                    peer.mSuppressed.insert(object.mId);
                peer.mBaseline.erase(object.mId);
                return send(connection, makeObjectUpdate(object, true, viewer, suppress));
            }

            const auto sendRecord = [&](const std::string& record) {
                if (record.empty())
                    return true;
                if (graph.mDynamicRecords.contains(record))
                    return publishDefinition(connection, peer, record, viewer);
                if (!peer.mRecords.insert(record).second)
                    return true;
                const auto node = mWorld->graph()->find(record);
                return node && send(connection, makeObjectUpdate(node->mState, false, viewer));
            };
            if (object.mRecordData && object.mAttributes.contains("EnchantmentId")
                && !publishDefinition(connection, peer, "record:" + std::get<std::string>(object.mAttributes.at("EnchantmentId")), viewer))
                return false;
            if (!object.mRecordData && !object.mRecord.empty()
                && !publishDefinition(connection, peer, object.mRecord, viewer))
                return false;
            if (object.mStack && !sendRecord(object.mRecord))
                return false;
            if (object.mKind == Kind::Equipment)
                for (const auto& [slot, record] : object.mSlots)
                    if (!sendRecord(record))
                        return false;

            peer.mSuppressed.erase(object.mId);
            auto state = graph.mReplication.project(object, player, &peer.mReplicatedCells);
            const double now = mWorld->motionTime();
            const auto bytes = known == peer.mBaseline.end() ? makeObjectUpdate(state, false, viewer, false, now)
                                                              : makeObjectDelta(known->second, state, viewer, now);
            if (bytes.empty())
                return true;
            if (!send(connection, bytes))
                return false;
            peer.mBaseline.insert_or_assign(object.mId, std::move(state));
            return true;
        }

        void publishChanges()
        {
            // Travel from a script or a paused interaction can occur after the region update.
            auto& graph = *mWorld->graph();
            if (std::ranges::any_of(mWorld->changedPositions(), [&](const auto& character) {
                    return !graph.mActiveCells.contains(mWorld->identity().mPositions.at(character).mCell);
                }))
                graph.mUpdateRegions();
            else if (graph.mSimulationDirty && graph.mPlaceActors)
                graph.mPlaceActors();
            const bool inventoryChanged = mWorld->graph()->mInventoryDirty;
            mWorld->clearPositionChanges();
            mWorld->graph()->mInventoryDirty = false;
            mWorld->graph()->mSimulationDirty = false;
            for (auto it = mPeers.begin(); it != mPeers.end();)
            {
                auto& [connection, peer] = *it++;
                if (peer.mDeadline || !peer.mActor)
                    continue;
                const auto character = mWorld->players().at(*peer.mActor).mCharacter;
                const auto& region = mWorld->identity().mPositions.at(character).mCell;
                if (inventoryChanged || !peer.mBookSent)
                {
                    const auto bag = mWorld->graph()->find("inventory:actor:" + std::to_string(*peer.mActor));
                    auto spells = mWorld->inventory().spellbook(bag);
                    const auto sendSpell = [&](const std::string& spell) {
                        return publishDefinition(connection, peer, "record:" + spell, character.toString());
                    };
                    if (peer.mSpells != spells && (!std::ranges::all_of(spells, sendSpell) || !send(connection, makeSpellbook(spells))))
                    {
                        disconnect(connection, 0, "Could not synchronize spellbook");
                        continue;
                    }
                    peer.mSpells = std::move(spells);
                    peer.mBookSent = true;
                }
                if (peer.mRegion == region)
                    continue;
                peer.mRegion = region;
                peer.mReplicatedCells = mWorld->replicationRegion(region);
                const auto viewer = character.toString();
                const auto& objects = mWorld->graph()->objects();
                // The client may drain a large handoff over several frames. Publish the actor's
                // new parent only after it has received the destination and its placed objects.
                const auto destination = mWorld->graph()->find(region);
                if (!destination || !send(connection, makeCellRegion(peer.mReplicatedCells))
                    || !publishObject(connection, peer, destination->mState, false, viewer)
                    || !std::ranges::all_of(objects, [&](const auto& entry) {
                        const auto& state = entry.second->mState;
                        return state.mId == "actor:" + std::to_string(*peer.mActor)
                            || publishObject(connection, peer, state, false, viewer);
                    })
                    || !send(connection, makePacket(MessageType::SnapshotEnd)))
                    disconnect(connection, 0, "Could not change simulation region");
            }
            mWorld->graph()->sendChanges([&](const LuaV2::ObjectState& object, bool removed) {
                for (auto it = mPeers.begin(); it != mPeers.end();)
                {
                    auto& [connection, peer] = *it++;
                    if (peer.mDeadline)
                        continue;
                    const auto viewer = mWorld->players().at(*peer.mActor).mCharacter.toString();
                    if (!publishObject(connection, peer, object, removed, viewer))
                        disconnect(connection, 0, "Could not send world update");
                }
            });
        }

        void tickPlayers(double seconds)
        {
            for (auto& [connection, peer] : mPeers)
            {
                if (peer.mActor)
                {
                    const auto& actor = mWorld->players().at(*peer.mActor).mActor;
                    mWorld->stepPlayer(*peer.mActor, peer.mMovement.take(actor.mTravelSequence), mRuntime->movement(), seconds);
                }
            }
        }

        bool send(HSteamNetConnection connection, std::span<const std::uint8_t> bytes)
        {
            const auto it = mPeers.find(connection);
            if (it == mPeers.end())
                return false;
            if (auto& channel = it->second.mChannel)
            {
                try
                {
                    channel->write(bytes);
                    return sendRaw(connection, channel->takeOutput());
                }
                catch (const SecurityError&)
                {
                    return false;
                }
            }
            return sendRaw(connection, bytes);
        }

        bool sendRaw(HSteamNetConnection connection, std::span<const std::uint8_t> bytes)
        {
            return mSockets.SendMessageToConnection(connection, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                       k_nSteamNetworkingSend_Reliable, nullptr)
                == k_EResultOK;
        }

        void publishCharacter(HSteamNetConnection connection, const Peer& peer)
        {
            if (peer.mDeadline || !peer.mActor || (!peer.mLocalHost && !peer.mPortable))
                return;
            const auto& player = mWorld->players().at(*peer.mActor);
            auto save = exportCharacter(mStore->data(), *mWorld, player);
            if (peer.mLocalHost)
                writeCharacter(mUserData, mWorld->identity().mId, save);
            else if (save.mData.size() > maxCharacterBytes
                || !send(connection, characterPacket(player.mCharacter, save.mData))
                || (peer.mLeaving && !send(connection, makePacket(MessageType::Leave))))
                throw std::runtime_error("Could not transfer portable character");
        }

        void saveCharacter(HSteamNetConnection connection, const Peer& peer)
        {
            if (mSinglePlayer || !mStore || peer.mDeadline || !peer.mActor)
                return;
            mStore->savePlayer(*mWorld, mWorld->players().at(*peer.mActor));
            if (peer.mLocalHost || peer.mLeaving)
                publishCharacter(connection, peer);
        }

        void saveDepartingPlayer(HSteamNetConnection connection, const Peer& peer)
        {
            if (mSavedOnExit)
                return;
            try
            {
                saveCharacter(connection, peer);
            }
            catch (const std::exception& e)
            {
                Log(Debug::Error) << "Could not save departing character: " << e.what();
            }
        }

        void depart(HSteamNetConnection connection, Peer& peer)
        {
            if (!peer.mActor)
                return;
            const auto actor = *peer.mActor;
            saveDepartingPlayer(connection, peer);
            if (!peer.mDeadline)
                mDepartures.push_back(mWorld->players().at(actor).mCharacter);
            mWorld->inventory().leave("actor:" + std::to_string(actor));
            mWorld->removePlayer(actor);
            mWorld->graph()->removePlayer("player:" + std::to_string(actor));
            peer.mActor.reset();
        }

        void disconnect(HSteamNetConnection connection, int reason, const char* message)
        {
            mSockets.CloseConnection(connection, reason, message, false);
            if (auto peer = mPeers.extract(connection))
                depart(connection, peer.mapped());
        }

        ISteamNetworkingSockets& mSockets;
        std::optional<WorldSession> mWorld;
        bool mSinglePlayer;
        bool mSavedOnExit = false;
        std::filesystem::path mUserData;
        Clock::time_point mNextSave = Clock::now() + multiplayerSaveInterval;
        std::optional<ListenerCredentials> mCredentials;
        std::optional<WorldStore> mStore;
        std::optional<SessionScripts> mRuntime;
        std::vector<CharacterId> mDepartures;
        HSteamListenSocket mListen = k_HSteamListenSocket_Invalid;
        HSteamNetPollGroup mPollGroup = k_HSteamNetPollGroup_Invalid;
        std::uint16_t mPort = 0;
        Clock::time_point mNextTick = Clock::now();
        int mSnapshotStep = 0;
        double mLocalElapsed = 0;
        double mPausedElapsed = 0;
        std::unordered_map<HSteamNetConnection, Peer> mPeers;
        std::vector<std::pair<HSteamNetConnection, ActivationRequest>> mActivations;
        static inline std::unordered_map<HSteamListenSocket, Impl*> sListeners;
    };

    Server::Server(Transport&, std::uint16_t port, std::optional<WorldSession> world, std::optional<WorldSave> save,
        bool singlePlayer, std::string bindAddress)
        : mImpl(std::make_unique<Impl>(port, std::move(world), save, singlePlayer, bindAddress))
    {
    }

    Server::~Server() = default;

    std::optional<std::string> Server::inviteCode() const
    {
        if (mImpl->mCredentials)
            return mImpl->mCredentials->inviteCode();
        return {};
    }

    std::uint32_t Server::connectLocal(std::function<void(std::uint32_t)> travelStarting)
    {
        if (!mImpl->mPeers.empty())
            throw std::logic_error("Expected an unused local server");
        HSteamNetConnection client, server;
        if (!mImpl->mSockets.CreateSocketPair(&client, &server, false, nullptr, nullptr))
            throw std::runtime_error("Could not open local world connection");
        if (!mImpl->mSockets.SetConnectionPollGroup(server, mImpl->mPollGroup))
        {
            mImpl->mSockets.CloseConnection(client, 0, nullptr, false);
            mImpl->mSockets.CloseConnection(server, 0, nullptr, false);
            throw std::runtime_error("Could not attach local world connection");
        }
        auto& peer = mImpl->mPeers.try_emplace(server).first->second;
        peer.mDeadline = Clock::now() + handshakeTimeout;
        peer.mLocalHost = true;
        peer.mLocalTravelStarting = std::move(travelStarting);
        return client;
    }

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

    CharacterSave Server::characterSave(ActorId actor)
    {
        return exportCharacter(store().data(), *mImpl->mWorld, mImpl->mWorld->players().at(actor));
    }

    WorldStore& Server::store()
    {
        if (!mImpl->mStore)
            throw std::logic_error("No persistent server world");
        return *mImpl->mStore;
    }

    void Server::checkpoint()
    {
        if (!mImpl->mStore || !mImpl->mWorld)
            throw std::logic_error("No persistent server world");
        // A failed checkpoint must not schedule another save during the next replication tick.
        mImpl->mStore->saveChanges(*mImpl->mWorld, true);
    }

    void Server::saveCharactersOnExit()
    {
        // The host menu can show an error and retry while the session is still running.
        for (const auto& [connection, peer] : mImpl->mPeers)
            mImpl->saveCharacter(connection, peer);
        mImpl->mSavedOnExit = true;
    }

    bool Server::takeRestSaveRequest()
    {
        return mImpl->mSinglePlayer && mImpl->mWorld
            && std::exchange(mImpl->mWorld->graph()->mRestSaveRequested, false);
    }

    bool Server::saveIfDue(Clock::time_point now)
    {
        auto& next = mImpl->mNextSave;
        if (mImpl->mSinglePlayer || !mImpl->mStore || now < next)
            return false;
        // Skip missed intervals after a stall. Never retry disk errors on every frame.
        next += multiplayerSaveInterval * (1 + (now - next) / multiplayerSaveInterval);
        checkpoint();
        for (const auto& [connection, peer] : mImpl->mPeers)
        {
            try
            {
                mImpl->publishCharacter(connection, peer);
            }
            catch (const std::exception& e)
            {
                Log(Debug::Error) << "Could not publish character: " << e.what();
            }
        }
        return true;
    }

    void Server::pollBeforeEntry()
    {
        mImpl->poll();
        // Loading time must never turn into catch-up ticks when the player enters.
        mImpl->mNextTick = Clock::now() + movementInterval;
    }

    void Server::poll()
    {
        mImpl->poll();
        const auto now = Clock::now();
        for (int tick = 0; now >= mImpl->mNextTick && tick < maxCatchUpTicks; ++tick)
        {
            if (mImpl->mWorld)
            {
                mImpl->mWorld->stepKinematics(movementSeconds);
                mImpl->tickPlayers(movementSeconds);
                mImpl->tick(movementSeconds, false);
            }
            mImpl->mNextTick += movementInterval;
        }
        if (mImpl->mNextTick <= now)
            mImpl->mNextTick = now + movementInterval;
        try
        {
            saveIfDue(now);
        }
        catch (const std::exception& e)
        {
            Log(Debug::Error) << "Multiplayer checkpoint failed: " << e.what();
        }
    }

    Server::LocalPose Server::advanceLocal(
        double seconds, std::optional<LuaV2::Movement> input, std::uint32_t travel, bool paused)
    {
        auto& server = *mImpl;
        if (server.mListen != k_HSteamListenSocket_Invalid || !server.mWorld)
            throw std::logic_error("Direct movement requires a private world");
        server.poll();
        if (server.mPeers.size() != 1 || !server.mPeers.begin()->second.mActor)
            throw std::runtime_error("Missing private player");

        const auto id = *server.mPeers.begin()->second.mActor;
        auto& world = *server.mWorld;
        const auto actor = world.graph()->find("actor:" + std::to_string(id));
        const auto start = actor->mState.mPosition;
        seconds = std::clamp(seconds, 0., maxCatchUpTicks * movementSeconds);
        if (paused)
        {
            // Keep UI transactions responsive without advancing physics or accumulating catch-up time.
            server.mPausedElapsed += seconds;
            const auto& peer = server.mPeers.begin()->second;
            if (server.mPausedElapsed >= 1.0 / replicationHz || peer.mChoice || !peer.mInventory.empty())
            {
                server.tick(0, true);
                server.mPausedElapsed = 0;
            }
        }
        else
        {
            // Integrate the fractional end of a render frame as well. This is real movement,
            // never extrapolation beyond the time elapsed. Run scripts on the shared fixed clock.
            double remaining = seconds;
            while (remaining > 1e-7)
            {
                const double dt = std::min(remaining, movementSeconds - server.mLocalElapsed);
                const auto& state = world.players().at(id).mActor;
                std::optional<MovementIntent> intent;
                if (input && travel == state.mTravelSequence)
                {
                    intent = MovementIntent{ state.mMovementSequence + 1, *input, travel };
                    input->mJump = false;
                }
                world.stepKinematics(dt);
                world.stepPlayer(id, intent, server.mRuntime->movement(), dt);
                remaining -= dt;
                server.mLocalElapsed += dt;
                if (server.mLocalElapsed >= movementSeconds - 1e-7)
                {
                    server.mLocalElapsed = 0;
                    server.tick(movementSeconds, false);
                }
            }
        }

        const auto& state = world.players().at(id).mActor;
        const auto end = actor->mState.mPosition;
        const float speed = !paused && seconds > 0 && travel == state.mTravelSequence
            ? static_cast<float>(std::hypot(end.mX - start.mX, end.mY - start.mY, end.mZ - start.mZ) / seconds)
            : 0.f;
        return { state, end, speed };
    }
}
