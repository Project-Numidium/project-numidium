#include "client.hpp"
#include "charactersave.hpp"
#include <components/misc/strings/conversion.hpp>
#include "endpoint.hpp"
#include "securechannel.hpp"
#include "interactionprotocol.hpp"
#include "combatprotocol.hpp"
#include "inventoryprotocol.hpp"

#include "actorprotocol.hpp"
#include "characterprotocol.hpp"
#include "worldprotocol.hpp"

#include <charconv>
#include <chrono>
#include <cmath>
#include <deque>
#include <utility>

#include <steam/steamnetworkingsockets.h>

namespace Network
{
    using Clock = std::chrono::steady_clock;

    struct Client::Impl
    {
        Impl(std::uint16_t port, Hello hello, bool chooseCharacter, std::uint32_t local, const Destination& destination)
            : mSockets(*SteamNetworkingSockets())
            , mHello(hello)
            , mContent(Misc::StringUtils::toHex({ reinterpret_cast<const char*>(hello.data() + headerSize),
                  ContentFingerprint{}.size() }))
            , mManualSelection(chooseCharacter)
            , mExpectsWorld(!matchesContent(hello, ContentFingerprint{}))
        {
            if (local)
            {
                mConnection = local;
                return;
            }
            const auto address = parseEndpoint(destination.mAddress, port, false);
            if (!destination.mInvite.empty())
                mChannel = std::make_unique<SecureChannel>(destination.mProfile, destination.mInvite);
            else if (!address.IsLocalHost())
                throw std::invalid_argument("A server invite code is required to join remotely");
            SteamNetworkingConfigValue_t option;
            option.SetInt32(k_ESteamNetworkingConfig_IP_AllowWithoutAuth, 2);
            mConnection = mSockets.ConnectByIPAddress(address, 1, &option);
            if (mConnection == k_HSteamNetConnection_Invalid)
                throw std::runtime_error("Could not connect to the requested address");
        }

        ~Impl() { mSockets.CloseConnection(mConnection, 0, nullptr, false); }

        void send(std::span<const std::uint8_t> packet)
        {
            if (!mChannel)
                return sendRaw(packet);
            mChannel->write(packet);
            sendRaw(mChannel->takeOutput());
        }

        void sendRaw(std::span<const std::uint8_t> packet)
        {
            if (mSockets.SendMessageToConnection(mConnection, packet.data(), static_cast<std::uint32_t>(packet.size()),
                    k_nSteamNetworkingSend_Reliable, nullptr)
                != k_EResultOK)
                throw ConnectionClosed("Could not send a message to the server");
        }

        void poll()
        {
            SteamNetConnectionInfo_t info{};
            if (!mSockets.GetConnectionInfo(mConnection, &info))
                throw ConnectionClosed("Lost the connection to the server");
            if (info.m_eState == k_ESteamNetworkingConnectionState_ClosedByPeer
                || info.m_eState == k_ESteamNetworkingConnectionState_ProblemDetectedLocally)
                throw ConnectionClosed(info.m_szEndDebug);
            if (!mConnected && Clock::now() >= mDeadline)
                throw ConnectionClosed(mAssignment ? "World snapshot timed out" : "Connection timed out");
            if (info.m_eState != k_ESteamNetworkingConnectionState_Connected)
                return;
            if (mHello && !mHandshakeStarted)
            {
                mHandshakeStarted = true;
                if (mChannel)
                {
                    mChannel->start();
                    sendRaw(mChannel->takeOutput());
                }
                else
                {
                    send(*mHello);
                    mHello.reset();
                }
            }

            // Bound the amount of network work per frame.
            for (int i = 0; i < 128; ++i)
            {
                SteamNetworkingMessage_t* message = nullptr;
                const int count = mSockets.ReceiveMessagesOnConnection(mConnection, &message, 1);
                if (count < 0)
                    throw ConnectionClosed("Could not receive server response");
                if (count == 0)
                    return;
                const auto release = [](SteamNetworkingMessage_t* value) { value->Release(); };
                std::unique_ptr<SteamNetworkingMessage_t, decltype(release)> guard(message, release);
                const bool wasConnected = mConnected;
                const std::span bytes(static_cast<const std::uint8_t*>(message->m_pData),
                    static_cast<std::size_t>(message->m_cbSize));
                if (mChannel)
                {
                    const auto data = mChannel->receive(bytes);
                    const auto output = mChannel->takeOutput();
                    if (!output.empty())
                        sendRaw(output);
                    if (mHello && mChannel->ready())
                    {
                        send(mChannel->clientHello(*mHello));
                        mHello.reset();
                    }
                    if (!data.empty())
                        receive(data);
                }
                else
                    receive(bytes);
                // Start CLIENT against exactly the snapshot, then deliver subsequent changes.
                if (!wasConnected && mConnected)
                    return;
            }
        }

        bool choosingCharacter() const { return mRoster.has_value() && !mRequestPending && !mConnected; }

        void requestCharacter(std::span<const std::uint8_t> packet, std::optional<CharacterId> id = {})
        {
            if (!choosingCharacter())
                throw std::logic_error("No character selection is pending");
            send(packet);
            mRequestedCharacter = id;
            mRequestPending = true;
        }

        void receiveAdmission(std::span<const std::uint8_t> bytes)
        {
            if (!mRoster)
            {
                if (isPacket(bytes, MessageType::CharacterPolicy) && mPortableContent.empty())
                {
                    mPortableContent = mContent;
                    return;
                }
                mRoster = readCharacterList(bytes, &mWorldName);
                if (!mRoster)
                    throw ConnectionClosed("Expected a character list");
                // The connection handshake is complete. Match the server's selection deadline,
                // including clients that immediately request their default character.
                mDeadline = Clock::now() + std::chrono::minutes(2);
                if (mManualSelection)
                    return;
                if (mRoster->empty())
                    requestCharacter(makeCreateCharacter(defaultCharacterName));
                else
                {
                    const auto id = mRoster->front().mId;
                    requestCharacter(makeSelectCharacter(id), id);
                }
                return;
            }

            if (!mRequestPending)
                throw ConnectionClosed("Unexpected response before character selection");
            if (isPacket(bytes, MessageType::CharacterRejected))
            {
                if (!mManualSelection)
                    throw ConnectionClosed("Server rejected default character");
                mUsingPortable = false;
                mRequestPending = false;
                return;
            }

            mAssignment = readPlayerAssignment(bytes);
            if (!mAssignment || (mRequestedCharacter && *mRequestedCharacter != mAssignment->mCharacter))
                throw ConnectionClosed("Expected matching player assignment");
            mRoster.reset();
            mDeadline = Clock::now() + responseTimeout;
        }

        void travelStarting(std::uint32_t sequence)
        {
            if (!mPendingTravel || mPendingTravel->mSequence != sequence || mTravelStarted)
                return;
            mTravelStarted = true;
            if (const auto target = mWorld->find(std::to_string(mPendingTravel->mTarget)))
                mWorld->travelStarting(target);
        }

        void receive(std::span<const std::uint8_t> bytes)
        {
            if (!mConnected && !mAssignment)
            {
                if (mExpectsWorld)
                    return receiveAdmission(bytes);
                if (!isPacket(bytes, MessageType::Welcome))
                    throw ConnectionClosed("Expected server welcome");
                mConnected = true;
            }
            else if (mConnected && mUsingPortable && isPacket(bytes, MessageType::Leave))
                mLeaveConfirmed = true;
            else if (mConnected && mUsingPortable && bytes.size() > headerSize + uuidSize
                && isPacket(bytes.first(headerSize), MessageType::PortableCharacter))
            {
                if (CharacterId::fromBytes(bytes.subspan(headerSize, uuidSize)) != mAssignment->mCharacter)
                    throw ConnectionClosed("Mismatched portable character");
                const auto data = std::as_bytes(bytes.subspan(headerSize + uuidSize));
                if (data.size() > maxCharacterBytes)
                    throw ConnectionClosed("Character update exceeds size limit");
                mCharacterUpdate.assign(data.begin(), data.end());
            }
            else if (mPendingCells && isPacket(bytes, MessageType::SnapshotEnd))
            {
                mWorld->mActiveCells = std::move(*mPendingCells);
                mPendingCells.reset();
                mWorld->mInventoryDirty = true;
                if (mConnected)
                    return;
                const auto player = mWorld->playerFor(mAssignment->mCharacter.toString());
                if (!player || player->mState.mActor != "actor:" + std::to_string(mAssignment->mActor)
                    || !mActors.contains(mAssignment->mActor) || !mWorld->find(player->mState.mCharacter))
                    throw ConnectionClosed("Incomplete player snapshot");
                mConnected = true;
            }
            else if (auto cells = readCellRegion(bytes); mAssignment && cells && !mPendingCells)
            {
                // Missing placements only imply a pickup once the whole cell snapshot has arrived.
                mWorld->mActiveCells.clear();
                mPendingCells = std::move(cells);
            }
            else if (auto spells = readSpellbook(bytes); mConnected && spells)
                mWorld->mSpells = std::move(*spells);
            else if (auto transaction = readInventoryTransaction(bytes); mConnected && transaction)
                mWorld->reportTransaction(std::move(*transaction));
            else if (const auto inventoryResult = readInventoryResult(bytes); mConnected && inventoryResult)
            {
                mWorld->reportResult(*inventoryResult);
            }
            else if (const auto sequence = readTravelStarting(bytes); mConnected && sequence)
                travelStarting(*sequence);
            else if (const auto result = readActivationResult(bytes); mConnected && result)
            {
                if (mResults.size() >= 256)
                    throw ConnectionClosed("Too many pending activation results");
                if (mPendingTravel && result->mSequence == mPendingTravel->mSequence)
                    mPendingTravel.reset();
                mResults.push_back(*result);
            }
            else if (mConnected && receiveActivated(bytes, *mWorld))
                return;
            else if (const auto event = readRemoteEvent(bytes); mAssignment && event)
                mWorld->deliver(*event);
            else if (const auto update = readObjectUpdate(bytes, mWorld.get()); mAssignment && update)
            {
                applyUpdate(*update);
                // A large exterior spans many polls. Time out a stalled transfer, not a busy one.
                if (!mConnected)
                    mDeadline = Clock::now() + responseTimeout;
            }
            else
                throw ConnectionClosed("Invalid server message");
        }

        void applyUpdate(const ObjectUpdate& update)
        {
            const auto& state = update.mState;
            const auto previous = mWorld->find(state.mId);
            if (previous && !update.mRemoved && previous->mState.mKind != state.mKind)
                throw ConnectionClosed("Invalid object class change");
            if (update.mSuppressed)
                mWorld->mSuppressedPlacements.insert(state.mNetworkId);
            else if (!update.mRemoved && state.mNetworkId && state.mId == std::to_string(state.mNetworkId))
                mWorld->mSuppressedPlacements.erase(state.mNetworkId);
            mWorld->apply(state, update.mRemoved);

            // Native diagnostics still display the door and the player movement sequence.
            if (update.mRemoved)
            {
                if (previous && previous->mState.mKind == LuaV2::Kind::Actor)
                    mActors.erase(previous->mState.mNetworkId);
                if (previous && mDoor && previous->mState.mNetworkId == mDoor->mId)
                    mDoor.reset();
            }
            else if (state.mKind == LuaV2::Kind::Door && state.mAttributes.contains("PrimaryDoor"))
            {
                const DoorState door{ state.mNetworkId, state.mRevision, state.mOpen };
                if (mDoor != door)
                    ++mDoorUpdates;
                mDoor = door;
            }
            else if (state.mKind == LuaV2::Kind::Actor)
            {
                if (std::abs(state.mPosition.mX) > 1000000 || std::abs(state.mPosition.mY) > 1000000
                    || std::abs(state.mPosition.mZ) > 1000000)
                    throw ConnectionClosed("Invalid actor position");
                mActors[state.mNetworkId] = { state.mNetworkId, static_cast<std::int32_t>(state.mPosition.mX),
                    static_cast<std::int32_t>(state.mPosition.mY), state.mRevision,
                    static_cast<std::int32_t>(state.mPosition.mZ), state.mRotation.mZ, state.mRotation.mX, state.mInertia,
                    state.mGrounded, state.mTravelSequence };
            }
        }

        ISteamNetworkingSockets& mSockets;
        HSteamNetConnection mConnection;
        std::optional<Hello> mHello;
        bool mHandshakeStarted = false;
        std::unique_ptr<SecureChannel> mChannel;
        const std::string mContent;
        const bool mManualSelection;
        const bool mExpectsWorld;
        std::string mWorldName;
        std::optional<CharacterList> mRoster;
        std::string mPortableContent;
        bool mUsingPortable = false;
        std::vector<std::byte> mCharacterUpdate;
        bool mLeaveConfirmed = false;
        std::optional<CharacterId> mRequestedCharacter;
        bool mRequestPending = false;
        static constexpr auto responseTimeout = std::chrono::seconds(10);
        Clock::time_point mDeadline = Clock::now() + responseTimeout;
        bool mConnected = false;
        std::shared_ptr<LuaV2::World> mWorld = std::make_shared<LuaV2::World>(false);
        std::uint32_t mActivationSequence = 0;
        std::optional<ActivationRequest> mPendingTravel;
        bool mTravelStarted = false;
        std::deque<ActivationResult> mResults;
        std::optional<DoorState> mDoor;
        std::size_t mDoorUpdates = 0;
        std::optional<PlayerAssignment> mAssignment;
        std::optional<std::set<std::string>> mPendingCells;
        std::map<ActorId, ActorState> mActors;
    };

    Client::Client(Transport&, std::uint16_t port, Hello hello, bool chooseCharacter, std::uint32_t local,
        Destination destination)
        : mImpl(std::make_unique<Impl>(port, hello, chooseCharacter, local, destination))
    {
    }

    Client::~Client() = default;

    std::shared_ptr<LuaV2::World> Client::world() const
    {
        return mImpl->mWorld;
    }

    void Client::poll()
    {
        try
        {
            mImpl->poll();
        }
        catch (const SecurityError& e)
        {
            throw ConnectionClosed(e.what());
        }
        flushRequests();
    }

    void Client::flushRequests()
    {
        if (connected() && mImpl->mWorld->mFinishedSpeech)
        {
            auto packet = makePacket<headerSize + sizeof(std::uint32_t)>(MessageType::SpeechFinished);
            writeUnsigned(packet.data() + headerSize, *mImpl->mWorld->mFinishedSpeech);
            send(packet);
            mImpl->mWorld->mFinishedSpeech.reset();
        }
        if (connected() && mImpl->mWorld->mChoice)
        {
            send(makeChoice(*mImpl->mWorld->mChoice));
            mImpl->mWorld->mChoice.reset();
        }
        auto& outgoing = mImpl->mWorld->mReplication.mOutgoing;
        while (connected() && !outgoing.empty())
        {
            send(makeRemoteEvent(outgoing.front()));
            outgoing.pop_front();
        }
        auto& combat = mImpl->mWorld->mCombatRequests;
        while (connected() && !combat.empty())
        {
            send(makeCombatRequest(combat.front()));
            combat.pop_front();
        }
        auto& requests = mImpl->mWorld->mInventoryRequests;
        while (connected() && !requests.empty())
        {
            send(makeInventoryRequest(requests.front()));
            requests.pop_front();
        }
    }

    bool Client::connected() const
    {
        return mImpl->mConnected;
    }

    void Client::send(std::span<const std::uint8_t> packet)
    {
        if (!connected())
            throw std::logic_error("The server has not admitted this client");
        mImpl->send(packet);
    }

    const std::string& Client::worldName() const
    {
        return mImpl->mWorldName;
    }

    bool Client::choosingCharacter() const
    {
        return mImpl->choosingCharacter();
    }

    std::span<const Character> Client::characters() const
    {
        if (!mImpl->mRoster)
            return {};
        return *mImpl->mRoster;
    }

    void Client::createCharacter(std::string_view name)
    {
        if (!validCharacterName(name))
            throw std::invalid_argument("Expected a printable UTF-8 character name of 1-64 bytes without outer spaces");
        mImpl->requestCharacter(makeCreateCharacter(name));
    }

    const std::string& Client::portableContent() const
    {
        return mImpl->mPortableContent;
    }

    void Client::useCharacter(CharacterId id, std::span<const std::byte> bytes)
    {
        if (mImpl->mPortableContent.empty())
            throw std::logic_error("Server does not allow portable characters");
        mImpl->requestCharacter(characterPacket(id, bytes), id);
        mImpl->mUsingPortable = true;
    }

    std::vector<std::byte> Client::takeCharacterUpdate()
    {
        return std::exchange(mImpl->mCharacterUpdate, {});
    }

    bool Client::leaveConfirmed() const
    {
        return mImpl->mLeaveConfirmed;
    }

    void Client::selectCharacter(CharacterId id)
    {
        mImpl->requestCharacter(makeSelectCharacter(id), id);
    }

    bool Client::requestActivation(std::string_view target, LuaV2::InteractionFocus focus)
    {
        // Only targets from an observed snapshot have a revision we can submit.
        std::uint32_t id;
        const auto [end, error] = std::from_chars(target.data(), target.data() + target.size(), id);
        if (error != std::errc{} || end != target.data() + target.size() || target != std::to_string(id))
            return false;
        const auto object = mImpl->mWorld->find(target);
        if (!object || !connected() || travelPending())
            return false;
        const ActivationRequest request{ id, object->mState.mRevision, ++mImpl->mActivationSequence, focus };
        send(makeActivation(request));
        const auto& flags = object->mState.mAttributes;
        if (const auto it = flags.find("Teleport"); it != flags.end() && it->second == LuaV2::Value(true))
        {
            mImpl->mPendingTravel = request;
            mImpl->mTravelStarted = false;
        }
        return true;
    }

    void Client::travelStarting(std::uint32_t sequence)
    {
        mImpl->travelStarting(sequence);
    }

    bool Client::travelPending() const
    {
        return mImpl->mPendingTravel.has_value();
    }

    std::optional<ActivationResult> Client::takeActivationResult()
    {
        if (mImpl->mResults.empty())
            return {};
        const auto result = mImpl->mResults.front();
        mImpl->mResults.pop_front();
        return result;
    }

    std::optional<DoorState> Client::door() const
    {
        return mImpl->mDoor;
    }

    std::size_t Client::doorUpdates() const
    {
        return mImpl->mDoorUpdates;
    }

    std::optional<PlayerAssignment> Client::assignment() const
    {
        return connected() ? mImpl->mAssignment : std::nullopt;
    }

    std::optional<ActorId> Client::actorId() const
    {
        if (!connected() || !mImpl->mAssignment)
            return {};
        return mImpl->mAssignment->mActor;
    }

    const std::map<ActorId, ActorState>& Client::actors() const
    {
        return mImpl->mActors;
    }
}
