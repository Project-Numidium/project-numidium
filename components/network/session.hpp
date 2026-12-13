#ifndef OPENMW_NETWORK_SESSION_H
#define OPENMW_NETWORK_SESSION_H

#include "client.hpp"
#include "content.hpp"
#include "scripting/runtime.hpp"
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
                CharactersReady,
                CharacterRejected,
                Connected,
                ConnectionFailed,
                Disconnected
            };

            Type mType;
            std::string mReason;
        };

        Session(std::vector<std::filesystem::path> content, std::filesystem::path userData);
        void host(
            std::uint16_t port, std::string cell, std::optional<WorldId> worldId = {}, bool chooseCharacter = false);
        void join(std::string_view address, std::uint16_t port, bool chooseCharacter = false);
        std::span<const Character> characters() const;
        void createCharacter(std::string_view name);
        void selectCharacter(CharacterId id);
        void disconnect();
        std::optional<Event> poll(double frameDuration = 0);

        std::optional<PlayerAssignment> assignment() const { return mClient ? mClient->assignment() : std::nullopt; }

        bool isHosting() const { return mServer.has_value(); }
        bool isConnected() const { return mConnected; }
        bool isConnecting() const { return mPort != 0 && !mConnected; }

    private:
        struct PreparedContent
        {
            AccountId mAccount;
            Content::Manifest mManifest;
            std::optional<WorldSession> mWorld;
        };

        void start(std::uint16_t port, std::string cell, bool chooseCharacter);
        Client& selectingClient();
        void prepareConnection();
        void close();

        std::vector<std::filesystem::path> mContent;
        std::filesystem::path mUserData;
        std::uint16_t mPort = 0;
        std::string mCell;
        std::optional<WorldId> mWorldId;
        enum class Selection
        {
            Automatic,
            WaitingForList,
            Choosing,
            WaitingForAssignment
        };
        Selection mSelection = Selection::Automatic;
        bool mConnected = false;
        bool mDisconnectRequested = false;
        std::future<PreparedContent> mPreparation;
        std::future<PreparedContent> mCancelled;

        std::optional<Transport> mTransport;
        std::optional<Server> mServer;
        std::optional<Client> mClient;
        std::shared_ptr<const Scripting::Bundle> mScripts;
        std::optional<Scripting::Runtime> mClientRuntime;
    };
}

#endif
