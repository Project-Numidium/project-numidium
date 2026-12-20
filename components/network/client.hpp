#ifndef NUMIDIUM_NETWORK_CLIENT_H
#define NUMIDIUM_NETWORK_CLIENT_H

#include "activationprotocol.hpp"
#include "actor.hpp"
#include "character.hpp"
#include "door.hpp"
#include "identityprotocol.hpp"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>

namespace LuaV2
{
    class World;
}

namespace Network
{
    class Transport;

    struct ConnectionClosed : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    struct Destination
    {
        std::string mAddress = "127.0.0.1";
        std::string mInvite;
        std::filesystem::path mProfile;
    };

    class Client
    {
    public:
        Client(Transport& transport, std::uint16_t port, Hello hello, bool chooseCharacter = false,
            std::uint32_t local = 0, Destination destination = {});
        ~Client();
        Client(const Client&) = delete;
        Client& operator=(const Client&) = delete;

        // Wait for the server's welcome before allowing world requests.
        void poll();
        void flushRequests();
        bool connected() const;
        std::shared_ptr<LuaV2::World> world() const;
        void send(std::span<const std::uint8_t> packet);

        const std::string& worldName() const;
        bool choosingCharacter() const;
        std::span<const Character> characters() const;
        void createCharacter(std::string_view name);
        void selectCharacter(CharacterId id);
        const std::string& portableContent() const;
        void useCharacter(CharacterId id, std::span<const std::byte> bytes);
        std::vector<std::byte> takeCharacterUpdate();
        bool leaveConfirmed() const;

        bool requestActivation(std::string_view target, LuaV2::InteractionFocus focus = {});
        void travelStarting(std::uint32_t sequence);
        bool travelPending() const;
        std::optional<ActivationResult> takeActivationResult();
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
