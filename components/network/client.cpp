#include "client.hpp"

#include "actorprotocol.hpp"
#include "doorprotocol.hpp"

#include <chrono>

#include <steam/steamnetworkingsockets.h>

namespace Network
{
    using Clock = std::chrono::steady_clock;

    struct Client::Impl
    {
        Impl(std::uint16_t port, Hello hello)
            : mSockets(*SteamNetworkingSockets())
            , mHello(hello)
            , mExpectsWorld(!matchesContent(hello, ContentFingerprint{}))
        {
            SteamNetworkingIPAddr address;
            address.SetIPv4(0x7f000001, port);
            SteamNetworkingConfigValue_t option;
            option.SetInt32(k_ESteamNetworkingConfig_IPLocalHost_AllowWithoutAuth, 2);
            mConnection = mSockets.ConnectByIPAddress(address, 1, &option);
            if (mConnection == k_HSteamNetConnection_Invalid)
                throw std::runtime_error("Could not connect to the loopback server");
        }

        ~Impl() { mSockets.CloseConnection(mConnection, 0, nullptr, false); }

        void send(std::span<const std::uint8_t> packet)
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
                throw ConnectionClosed("Connection timed out");
            if (info.m_eState != k_ESteamNetworkingConnectionState_Connected)
                return;
            if (mHello)
            {
                send(*mHello);
                mHello.reset();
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
                receive({ static_cast<const std::uint8_t*>(message->m_pData),
                    static_cast<std::size_t>(message->m_cbSize) });
            }
        }

        void receive(std::span<const std::uint8_t> bytes)
        {
            if (!mConnected)
            {
                if (mExpectsWorld)
                {
                    mAssignment = readPlayerAssignment(bytes);
                    if (!mAssignment)
                        throw ConnectionClosed("Expected player assignment");
                }
                else if (!isPacket(bytes, MessageType::Welcome))
                    throw ConnectionClosed("Expected server welcome");
                mConnected = true;
            }
            else if (const auto door = readDoorSnapshot(bytes))
            {
                mDoor = door;
                ++mDoorUpdates;
            }
            else if (const auto actor = readActorSnapshot(bytes))
                mActors.insert_or_assign(actor->mId, *actor);
            else if (const auto removed = readActorMessage(bytes, MessageType::ActorRemoved))
                mActors.erase(*removed);
            else
                throw ConnectionClosed("Invalid server message");
        }

        ISteamNetworkingSockets& mSockets;
        HSteamNetConnection mConnection;
        std::optional<Hello> mHello;
        const bool mExpectsWorld;
        Clock::time_point mDeadline = Clock::now() + std::chrono::seconds(10);
        bool mConnected = false;
        std::optional<DoorState> mDoor;
        std::size_t mDoorUpdates = 0;
        std::optional<PlayerAssignment> mAssignment;
        std::map<ActorId, ActorState> mActors;
    };

    Client::Client(Transport&, std::uint16_t port, Hello hello)
        : mImpl(std::make_unique<Impl>(port, hello))
    {
    }

    Client::~Client() = default;

    void Client::poll()
    {
        mImpl->poll();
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
        return mImpl->mAssignment;
    }

    std::optional<ActorId> Client::actorId() const
    {
        if (!mImpl->mAssignment)
            return {};
        return mImpl->mAssignment->mActor;
    }

    const std::map<ActorId, ActorState>& Client::actors() const
    {
        return mImpl->mActors;
    }
}
