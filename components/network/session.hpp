#ifndef OPENMW_NETWORK_SESSION_H
#define OPENMW_NETWORK_SESSION_H

#include "client.hpp"
#include "content.hpp"
#include "server.hpp"

#include <future>
#include <string_view>

namespace Network
{
    // One game process has a single client and, when hosting, a local server.
    class Session
    {
    public:
        struct Event
        {
            enum class Type
            {
                Connected,
                ConnectionFailed,
                Disconnected
            };

            Type mType;
            std::string mReason;
        };

        explicit Session(std::vector<std::filesystem::path> content);
        void host(std::uint16_t port, std::string cell);
        void join(std::string_view address, std::uint16_t port);
        void disconnect();
        std::optional<Event> poll();

        bool isHosting() const { return mServer.has_value(); }
        bool isConnected() const { return mConnected; }
        bool isConnecting() const { return mPort != 0 && !mConnected; }

    private:
        struct PreparedContent
        {
            ContentFingerprint mFingerprint;
            std::optional<WorldSession> mWorld;
        };

        void start(std::uint16_t port, std::string cell);
        void prepareConnection();
        void close();

        std::vector<std::filesystem::path> mContent;
        std::uint16_t mPort = 0;
        std::string mCell;
        bool mConnected = false;
        bool mDisconnectRequested = false;
        std::future<PreparedContent> mPreparation;
        std::future<PreparedContent> mCancelled;

        std::optional<Transport> mTransport;
        std::optional<Server> mServer;
        std::optional<Client> mClient;
    };
}

#endif
