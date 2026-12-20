#ifndef NUMIDIUM_NETWORK_SERVER_H
#define NUMIDIUM_NETWORK_SERVER_H

#include "worldstore.hpp"
#include "charactersave.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace Network
{
    inline constexpr auto multiplayerSaveInterval = std::chrono::minutes(5);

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
        Server(Transport& transport, std::uint16_t port, std::optional<WorldSession> world = {},
            std::optional<WorldSave> save = {}, bool singlePlayer = false, std::string bindAddress = "127.0.0.1");
        ~Server();
        Server(const Server&) = delete;
        Server& operator=(const Server&) = delete;

        std::uint32_t connectLocal(std::function<void(std::uint32_t)> travelStarting = {});
        std::optional<std::string> inviteCode() const;
        std::uint16_t port() const;
        std::optional<WorldId> worldId() const;
        // Process admission without running gameplay or dispatching pending UI actions.
        void pollBeforeEntry();
        void poll();

        struct LocalPose
        {
            ActorState mActor;
            Physics::Point mPosition;
            float mSpeed = 0;
        };

        // Private worlds are driven by the rendered frame. Only the local player's pose bypasses replication.
        LocalPose advanceLocal(double seconds, std::optional<LuaV2::Movement> input, std::uint32_t travel, bool paused);
        bool saveIfDue(std::chrono::steady_clock::time_point now);
        bool takeRestSaveRequest();
        void checkpoint();
        void saveCharactersOnExit();
        WorldStore& store();
        CharacterSave characterSave(ActorId actor);

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
