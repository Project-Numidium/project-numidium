#ifndef OPENMW_NETWORK_CLIENT_H
#define OPENMW_NETWORK_CLIENT_H

#include "actor.hpp"
#include "character.hpp"
#include "door.hpp"
#include "identityprotocol.hpp"

#include <map>
#include <memory>
#include <optional>
#include <stdexcept>

namespace Network
{
    class Transport;

    struct ConnectionClosed : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    class Client
    {
    public:
        Client(Transport& transport, std::uint16_t port, Hello hello, bool chooseCharacter = false);
        ~Client();
        Client(const Client&) = delete;
        Client& operator=(const Client&) = delete;

        // Wait for the server's welcome before allowing world requests.
        void poll();
        bool connected() const;
        void send(std::span<const std::uint8_t> packet);

        bool choosingCharacter() const;
        std::span<const Character> characters() const;
        void createCharacter(std::string_view name);
        void selectCharacter(CharacterId id);

        std::optional<DoorState> door() const;
        std::size_t doorUpdates() const;
        std::optional<PlayerAssignment> assignment() const;
        std::optional<ActorId> actorId() const;
        const std::map<ActorId, ActorState>& actors() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
