#ifndef OPENMW_NETWORK_SERVER_H
#define OPENMW_NETWORK_SERVER_H

#include "worldstore.hpp"

#include <cstdint>
#include <memory>
#include <optional>

namespace Network
{
    // Initialize once per process and keep alive until all listeners and connections are closed.
    // Drive callbacks and server operations from the same thread.
    class Transport
    {
    public:
        Transport();
        ~Transport();
        Transport(const Transport&) = delete;
        Transport& operator=(const Transport&) = delete;

        void poll();
    };

    class Server
    {
    public:
        // The first protocol only admits local connections.
        Server(Transport& transport, std::uint16_t port, std::optional<WorldSession> world = {},
            std::optional<WorldSave> save = {});
        ~Server();
        Server(const Server&) = delete;
        Server& operator=(const Server&) = delete;

        std::uint16_t port() const;
        std::optional<WorldId> worldId() const;
        // Process requests and advance the world at most once every 50 ms.
        void poll();

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
