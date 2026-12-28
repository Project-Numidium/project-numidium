#ifndef NUMIDIUM_NETWORK_SESSION_H
#define NUMIDIUM_NETWORK_SESSION_H

#include "client.hpp"
#include "content.hpp"
#include "sessionscripts.hpp"
#include "server.hpp"

#include <atomic>
#include <future>
#include <string>
#include <string_view>

namespace Network
{
    std::vector<std::string> listenAddresses();
    bool validAddress(const std::string& host, bool listen);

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

        Session(std::vector<std::filesystem::path> content, std::filesystem::path userData,
            LuaV2::Runtime* application = nullptr, const VFS::Manager* vfs = nullptr);
        ~Session();
        void host(std::uint16_t port, std::string cell, std::optional<WorldId> worldId = {},
            bool chooseCharacter = false, std::vector<std::string> additionalCells = {},
            std::string bindAddress = "127.0.0.1", std::string name = {}, bool copyPrivate = false);
        std::vector<WorldSummary> worlds();
        const std::string& gameId() const { return mGameId; }
        // Immutable local assets may be shared with the renderer. Remote clients resolve their own copy.
        const auto& localContent() const { return mLocalContent; }
        const auto& content() const { return mContent; }
        const std::string& address() const { return isHosting() ? mBindAddress : mAddress; }
        std::uint16_t port() const { return mPort; }
        std::string worldName() const { return mClient ? mClient->worldName() : std::string{}; }
        void saveAndDisconnect();
        const std::string& failureCode() const { return mFailureCode; }
        void setTrainBaseSkills(bool enabled) { mTrainBaseSkills = enabled; }
        void setNormaliseRaceSpeed(bool normalise) { mNormaliseRaceSpeed = normalise; }
        void setStartingCell(std::string cell) { mStartingCell = std::move(cell); }
        void newGame(const std::string& overrideCell, bool bypass = false, std::optional<std::string> name = {});
        void singlePlayer(std::string cell, std::optional<WorldId> worldId, std::vector<std::string> additionalCells,
            std::string name = {});
        std::vector<WorldId> singlePlayerWorlds();
        std::vector<CharacterSummary> profiles(WorldId world);
        std::filesystem::path privateDirectory(WorldId world) const;
        void play(PlayRequest request);
        SnapshotId saveSnapshot(std::string_view name, std::string_view kind, std::optional<SnapshotId> overwrite,
            const std::vector<char>& jpeg, int limit);
        std::vector<char> screenshot(const PlayRequest& request);
        bool deleteSnapshot(const PlayRequest& request);
        const std::filesystem::path& userData() const { return mUserData; }
        AccountId account() const { return loadOrCreateAccountId(mUserData); }
        bool isSinglePlayer() const { return mSinglePlayer; }
        void join(std::string_view address, std::uint16_t port, bool chooseCharacter = false, std::string invite = {});
        std::optional<std::string> inviteCode() const { return mServer ? mServer->inviteCode() : std::nullopt; }
        std::vector<Character> characters(bool* canCreate = nullptr) const;
        bool takeAutosaveRequest() { return mSinglePlayer && mServer && mServer->takeAutosaveRequest(); }
        void createCharacter(std::string_view name);
        void selectCharacter(CharacterId id);
        void disconnect(std::string reason = "Disconnected by client");
        std::optional<Event> poll(double frameDuration = 0, bool pauseRequested = false);

        std::optional<PlayerAssignment> assignment() const { return mClient ? mClient->assignment() : std::nullopt; }

        Client& connectedClient();
        void enterWorld();
        Content::LoadStatus loadStatus() const
        {
            return mLoadStatus ? mLoadStatus->load() : Content::LoadStatus{};
        }
        bool waitingForEntry() const { return mSinglePlayer && mConnected && !mEnterWorld && !mDisconnectReason; }
        bool enteringWorld() const { return mEnterWorld && mConnected && !mDisconnectReason; }
        std::optional<LuaV2::Movement> takeMovementRequest();
        std::uint32_t movementSequence() const { return mMovementSequence; }
        Server::LocalPose advanceLocal(double seconds, const LuaV2::Movement& input);
        std::uint32_t submitMovement(const LuaV2::Movement& input);
        void setCast(Physics::Cast cast, LuaV2::ClientRaycast raycast)
        {
            mCast = std::move(cast);
            mClientRaycast = std::move(raycast);
        }

        bool isHosting() const { return mServer.has_value(); }
        bool isConnected() const { return mConnected; }
        bool isConnecting() const { return (mSinglePlayer || mPort != 0) && !mConnected; }

    private:
        struct PreparedContent
        {
            std::optional<AccountId> mAccount;
            Content::Manifest mManifest;
            std::optional<WorldSession> mWorld;
        };

        void start(std::uint16_t port, std::string cell, bool chooseCharacter, bool singlePlayer = false);
        Client& selectingClient();
        void prepareConnection();
        void close();

        std::vector<std::filesystem::path> mContent;
        std::string mGameId;
        std::filesystem::path mUserData;
        std::uint16_t mPort = 0;
        std::string mCell;
        std::string mBindAddress = "127.0.0.1";
        Destination mDestination;
        std::string mAddress;
        std::string mFailureCode;
        std::string mWorldName;
        bool mInitializeCharacter = false;
        bool mCopyPrivate = false;
        bool mNormaliseRaceSpeed = false;
        bool mTrainBaseSkills = false;
        std::vector<std::string> mAdditionalCells;
        std::string mStartingCell;
        std::optional<WorldId> mWorldId;
        enum class Selection
        {
            Automatic,
            WaitingForList,
            Choosing,
            WaitingForAssignment
        };
        Selection mSelection = Selection::Automatic;
        std::uint32_t mMovementSequence = 0;
        Physics::Cast mCast;
        LuaV2::ClientRaycast mClientRaycast;
        std::optional<PlayRequest> mPlayRequest;
        bool mEnterWorld = false;
        bool mSinglePlayer = false;
        bool mAdvancedLocally = false;
        bool mConnected = false;
        std::optional<std::string> mDisconnectReason;
        // An abandoned preparation can outlive the session that requested it.
        std::shared_ptr<std::atomic<Content::LoadStatus>> mLoadStatus;
        std::future<PreparedContent> mPreparation;
        std::future<PreparedContent> mCancelled;

        std::optional<Transport> mTransport;
        std::shared_ptr<const EsmLoader::WorldContent> mLocalContent;
        std::optional<Server> mServer;
        std::optional<Client> mClient;
        LuaV2::Runtime* mApplication;
        const VFS::Manager* mVfs;
        std::shared_ptr<const LuaV2::Bundle> mScripts;
        std::optional<SessionScripts> mClientRuntime;
    };
}

#endif
