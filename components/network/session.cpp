#include "session.hpp"
#include <components/luav2/bundle.hpp>

#include "actorprotocol.hpp"
#include "charactersave.hpp"
#include <components/debug/debuglog.hpp>
#include <components/misc/strings/conversion.hpp>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <thread>
#include <utility>

namespace Network
{
    using namespace std::chrono_literals;

    namespace
    {
        std::string classifyFailure(std::string_view reason)
        {
            constexpr std::pair<std::string_view, std::string_view> failures[] = {
                { "content", "ContentMismatch" }, { "invite", "InvalidInvite" }, { "TLS", "InvalidInvite" },
                { "listen", "BindFailed" }, { "address", "InvalidAddress" }, { "timed out", "Timeout" },
                { "already connected", "DuplicateAccount" }, { "is full", "Full" },
                { "compatible Project Numidium", "VersionMismatch" }, { "Server stopped", "Stopped" },
                { "locked", "Locked" }, { "multiplayer-account", "AccountKey" },
            };
            for (const auto& [part, code] : failures)
                if (reason.find(part) != reason.npos)
                    return std::string(code);
            return "Unknown";
        }
    }

    Session::Session(std::vector<std::filesystem::path> content, std::filesystem::path userData,
        LuaV2::Runtime* application, const VFS::Manager* vfs)
        : mContent(std::move(content))
        , mUserData(std::move(userData))
        , mApplication(application)
        , mVfs(vfs)
    {
    }

    Session::~Session()
    {
        if (mConnected)
            close();
    }

    void Session::host(std::uint16_t port, std::string cell, std::optional<WorldId> worldId, bool chooseCharacter,
        std::vector<std::string> additionalCells, std::string bindAddress, std::string name, bool copyPrivate,
        bool portableCharacters)
    {
        if (copyPrivate && (!worldId || !validCharacterName(name)))
            throw std::invalid_argument("Choose a private world and a name for its copy");
        if (worldId && !copyPrivate && std::filesystem::is_regular_file(
            mUserData / "multiplayer" / "worlds" / worldId->toString() / "singleplayer"))
            throw std::invalid_argument("Host a copy of the private world");
        if (cell.empty())
            throw std::invalid_argument("Hosting requires a starting cell");
        start(port, std::move(cell), chooseCharacter);
        mBindAddress = std::move(bindAddress);
        mWorldName = std::move(name);
        mCopyPrivate = copyPrivate;
        mPortableCharacters = portableCharacters;
        mWorldId = worldId;
        mAdditionalCells = std::move(additionalCells);
    }

    bool Session::newGame(const std::string& overrideCell, bool bypass, bool waitForEntry)
    {
        if (mStartingCell.empty())
            return false;
        singlePlayer(overrideCell.empty() ? mStartingCell : overrideCell, {}, {});
        mInitializeCharacter = !bypass && overrideCell.empty();
        mEnterWorld = !waitForEntry;
        return true;
    }

    void Session::singlePlayer(std::string cell, std::optional<WorldId> worldId, std::vector<std::string> additionalCells)
    {
        if (worldId)
        {
            std::ifstream input(mUserData / "multiplayer" / "worlds" / worldId->toString() / "singleplayer");
            if (!(input >> std::quoted(cell)))
                throw std::runtime_error("Missing single-player world configuration");
            additionalCells.clear();
            for (std::string next; input >> std::quoted(next);)
                additionalCells.push_back(next);
        }
        if (cell.empty())
            throw std::invalid_argument("A starting cell is required");
        start(0, std::move(cell), false, true);
        mWorldId = worldId;
        mAdditionalCells = std::move(additionalCells);
        mEnterWorld = true;
    }

    std::filesystem::path Session::privateDirectory(WorldId world) const
    {
        const auto directory = mUserData / "multiplayer" / "worlds" / world.toString();
        if (mSinglePlayer && mServer && mServer->worldId() == world)
            return directory;
        if (!std::filesystem::is_regular_file(directory / "singleplayer"))
            throw std::runtime_error("Expected a private game");
        return directory;
    }

    std::vector<WorldSummary> Session::worlds()
    {
        if (mSinglePlayer && mServer)
        {
            if (const auto id = mServer->worldId())
                return listWorlds(mUserData, mContent, ActiveWorldDatabase{ *id, mServer->store().database() });
        }
        return listWorlds(mUserData, mContent);
    }

    std::vector<CharacterSummary> Session::profiles(WorldId world, bool* canCreate)
    {
        const auto directory = privateDirectory(world);
        Sqlite3::Db file;
        if (!mSinglePlayer || !mServer || mServer->worldId() != world)
            file = readSave(directory / "world.sqlite3");
        auto& db = file ? *file : mServer->store().database();
        auto list = readCharacters(db, account());
        const bool full = list.size() >= maxCharacters;
        if (canCreate)
            *canCreate = !full;
        auto content = characterContent(db);
        // Pre-catalogue worlds did not store the client-visible content digest.
        if (content.empty() && std::filesystem::is_regular_file(mUserData / "multiplayer" / "characters.sqlite3"))
        {
            const auto fingerprint = Content::fingerprint(mContent);
            content = Misc::StringUtils::toHex({ reinterpret_cast<const char*>(fingerprint.data()), fingerprint.size() });
        }
        for (auto& profile : savedCharacters(mUserData, content))
        {
            auto found = std::ranges::find(list, profile.mId, &CharacterSummary::mId);
            if (found == list.end())
            {
                if (!full)
                    list.push_back(std::move(profile));
            }
            else if (!assignment() || assignment()->mCharacter != profile.mId)
            {
                found->mName = profile.mName;
                found->mClass = profile.mClass;
                found->mLevel = profile.mLevel;
            }
        }
        return list;
    }

    SnapshotId Session::saveSnapshot(std::string_view name, std::string_view kind, std::optional<SnapshotId> overwrite,
        const std::vector<char>& jpeg, int limit)
    {
        if (!mConnected || !mSinglePlayer || !mServer || mDisconnectReason)
            throw std::logic_error("Snapshots require an active private world");
        const auto player = assignment().value();
        mServer->checkpoint();
        auto character = mServer->characterSave(player.mActor);
        auto& store = mServer->store();
        auto& db = store.database();
        const auto graph = mClient->world();
        const auto number = [](const auto& object, const char* field) {
            if (object && object->mState.mAttributes.contains(field))
                if (const auto* value = std::get_if<double>(&object->mState.mAttributes.at(field)))
                    return *value;
            return 0.;
        };
        savePreview(db, player.mCharacter, jpeg, number(graph->find("actor:" + std::to_string(player.mActor)), "MaxHealth"),
            number(graph->find("simulation"), "Seconds"));
        const auto directory = privateDirectory(player.mWorld);
        if (!mWorldId)
        {
            std::filesystem::create_directories(directory);
            std::ofstream file(directory / "singleplayer");
            file << std::quoted(mCell) << '\n';
            for (const auto& cell : mAdditionalCells)
                file << std::quoted(cell) << '\n';
            file.close();
            if (!file)
                throw std::runtime_error("Could not save single-player world configuration");
            mWorldId = player.mWorld;
        }
        const auto id = createSnapshot(db, directory, account(), player.mCharacter, name, kind, overwrite, limit);
        writeCharacter(mUserData, player.mWorld, character);
        if (store.needsCharacterRefresh(player.mCharacter))
            store.markCharacterCurrent(player.mCharacter);
        store.publishPrivateSave();
        return id;
    }

    std::vector<char> Session::screenshot(const PlayRequest& request)
    {
        const auto directory = privateDirectory(request.mWorld);
        const auto character = request.mCharacter.value();
        if (request.mSnapshot)
        {
            auto source = readSave(snapshotPath(directory, *request.mSnapshot));
            checkSnapshot(*source, request.mWorld, account(), character);
            return readPreview(*source, character);
        }
        const auto roster = profiles(request.mWorld);
        if (std::ranges::find(roster, character, &CharacterSummary::mId) == roster.end())
            return {};
        if (mSinglePlayer && mServer && mServer->worldId() == request.mWorld)
            return readPreview(mServer->store().database(), character);
        return readPreview(*readSave(directory / "world.sqlite3"), character);
    }

    bool Session::deleteSnapshot(const PlayRequest& request)
    {
        const auto file = snapshotPath(privateDirectory(request.mWorld), request.mSnapshot.value());
        checkSnapshot(*readSave(file), request.mWorld, account(), request.mCharacter.value());
        return std::filesystem::remove(file);
    }

    void Session::play(PlayRequest request)
    {
        if (request.mRestoreCharacter && !request.mSnapshot)
            throw std::invalid_argument("Restoring a character requires a snapshot");
        if (request.mCharacter.has_value() != request.mNewName.empty()
            || (!request.mCharacter && !validCharacterName(request.mNewName)))
            throw std::invalid_argument("Expected one character or a new character name");

        singlePlayer({}, request.mWorld, {});
        mInitializeCharacter = !request.mCharacter;
        mSelection = Selection::WaitingForList;
        mPlayRequest = std::move(request);
    }

    std::vector<WorldId> Session::singlePlayerWorlds() const
    {
        const auto directory = mUserData / "multiplayer" / "worlds";
        std::vector<std::pair<std::filesystem::file_time_type, WorldId>> saves;
        if (std::filesystem::is_directory(directory))
        {
            for (const auto& entry : std::filesystem::directory_iterator(directory))
            {
                const auto id = WorldId::parse(entry.path().filename().string());
                const auto file = entry.path() / "world.sqlite3";
                if (id && std::filesystem::is_regular_file(file)
                    && std::filesystem::is_regular_file(entry.path() / "singleplayer"))
                    saves.emplace_back(std::filesystem::last_write_time(file), *id);
            }
        }
        std::ranges::sort(saves, std::greater{}, &decltype(saves)::value_type::first);
        std::vector<WorldId> ids;
        for (const auto& save : saves)
            ids.push_back(save.second);
        return ids;
    }

    void Session::join(std::string_view address, std::uint16_t port, bool chooseCharacter, std::string invite)
    {
        if (address.empty())
            throw std::invalid_argument("A server address is required");
        start(port, {}, chooseCharacter);
        mAddress = address;
        mDestination = { std::string(address), std::move(invite), mUserData };
    }

    void Session::start(std::uint16_t port, std::string cell, bool chooseCharacter, bool singlePlayer)
    {
        if (mPort != 0 || mSinglePlayer)
            throw std::logic_error("Disconnect before starting another network session");
        if ((!singlePlayer && port == 0) || mContent.empty())
            throw std::invalid_argument("A network session requires a port and loaded content");
        mFailureCode.clear();
        mSelection = chooseCharacter ? Selection::WaitingForList : Selection::Automatic;
        mSinglePlayer = singlePlayer;
        mPort = port;
        mCell = std::move(cell);
    }

    std::vector<Character> Session::characters(bool* canCreate) const
    {
        if (!mClient || mSelection == Selection::Automatic)
            return {};
        const auto roster = mClient->characters();
        if (canCreate)
            *canCreate = roster.size() < maxCharacters;
        std::vector<Character> list(roster.begin(), roster.end());
        if (mClient->choosingCharacter())
            for (const auto& profile : savedCharacters(mUserData, mClient->portableContent()))
            {
                const auto it = std::ranges::find(list, profile.mId, &Character::mId);
                if (it == list.end())
                {
                    if (roster.size() < maxCharacters)
                        list.push_back({ profile.mId, profile.mName, true });
                }
                else
                {
                    it->mName = profile.mName;
                    it->mPortable = true;
                }
            }
        return list;
    }

    Client& Session::selectingClient()
    {
        if (mDisconnectReason || !mClient || !mClient->choosingCharacter())
            throw std::logic_error("Wait for the server's character list before selecting a character");
        return *mClient;
    }

    void Session::createCharacter(std::string_view name)
    {
        selectingClient().createCharacter(name);
        mSelection = Selection::WaitingForAssignment;
    }

    void Session::selectCharacter(CharacterId id)
    {
        auto& client = selectingClient();
        const bool historical = mPlayRequest && mPlayRequest->mRestoreCharacter;
        const auto profile = historical || client.portableContent().empty()
            ? std::nullopt : savedCharacter(mUserData, id, client.portableContent());
        const bool refresh = mSinglePlayer && mServer && mServer->store().needsCharacterRefresh(id);
        if (refresh && !profile)
            throw std::runtime_error("Latest character save unavailable for this world");
        const auto roster = client.characters();
        const bool resume = !refresh && profile && mServer && profile->mSource == mServer->worldId()
            && std::ranges::find(roster, id, &Character::mId) != roster.end();
        if (profile && !resume)
        {
            if (profile->mData.size() > maxCharacterBytes)
                throw std::runtime_error("Character exceeds transfer size");
            client.useCharacter(id, profile->mData);
            mPortableGuest = !mServer;
        }
        else
            client.selectCharacter(id);
        mSelection = Selection::WaitingForAssignment;
    }

    Client& Session::connectedClient()
    {
        if (!mConnected || !mClient || mDisconnectReason)
            throw std::logic_error("Wait for network admission");
        return *mClient;
    }

    void Session::enterWorld()
    {
        connectedClient();
        mEnterWorld = true;
    }

    std::optional<LuaV2::Movement> Session::takeMovementRequest()
    {
        return mClientRuntime ? mClientRuntime->takeMovementRequest() : std::nullopt;
    }

    Server::LocalPose Session::advanceLocal(double seconds, const LuaV2::Movement& input)
    {
        if (!mSinglePlayer || !enteringWorld() || mAdvancedLocally)
            throw std::logic_error("Expected one local movement step per private frame");
        auto& client = connectedClient();
        client.flushRequests();
        const auto travel = client.actors().at(client.assignment()->mActor).mTravelSequence;
        auto pose = mServer->advanceLocal(seconds, input, travel, false);
        mMovementSequence = pose.mActor.mMovementSequence;
        mAdvancedLocally = true;
        return pose;
    }

    std::uint32_t Session::submitMovement(const LuaV2::Movement& input)
    {
        if (mSinglePlayer)
            throw std::logic_error("Private movement must be applied synchronously");
        auto& client = connectedClient();
        const auto& actor = client.actors().at(client.assignment().value().mActor);
        client.send(makeMovement({ ++mMovementSequence, input, actor.mTravelSequence }));
        return mMovementSequence;
    }

    void Session::disconnect(std::string reason)
    {
        if ((mSinglePlayer || mPort != 0) && !mDisconnectReason)
            mDisconnectReason = std::move(reason);
    }

    void Session::saveAndDisconnect()
    {
        if (!mServer || mSinglePlayer || !mConnected || mDisconnectReason)
            throw std::logic_error("No active hosted world");
        mServer->saveCharactersOnExit();
        disconnect();
    }

    void Session::receiveCharacter()
    {
        auto data = mClient->takeCharacterUpdate();
        if (data.empty())
            return;
        const auto current = mClient->assignment().value();
        writeCharacter(mUserData, current.mWorld, { current.mCharacter, {}, std::move(data) },
            mClient->portableContent());
    }

    void Session::close()
    {
        if (mPortableGuest && mConnected && mClient && mClient->connected())
        {
            try
            {
                // The server owns the final state. Bound the wait in case the connection was lost.
                mClient->send(makePacket(MessageType::Leave));
                const auto deadline = std::chrono::steady_clock::now() + 2s;
                while (!mClient->leaveConfirmed() && std::chrono::steady_clock::now() < deadline)
                {
                    mTransport->poll();
                    mClient->poll();
                    if (!mClient->leaveConfirmed())
                        std::this_thread::sleep_for(2ms);
                }
                receiveCharacter();
                if (!mClient->leaveConfirmed())
                    Log(Debug::Warning) << "Timed out waiting for final portable character";
            }
            catch (const std::exception& e)
            {
                Log(Debug::Error) << "Could not receive final portable character: " << e.what();
            }
        }
        mPortableGuest = false;
        mClientRuntime.reset();
        mScripts.reset();
        mClient.reset();
        mServer.reset();
        mMovementSequence = 0;
        mLoadStatus.reset();
        mEnterWorld = false;
        mConnected = false;
        mDisconnectReason.reset();
        mPort = 0;
        mSinglePlayer = false;
        mAdvancedLocally = false;
        mWorldId.reset();
        mPlayRequest.reset();
        mAdditionalCells.clear();
        mDestination = {};
        mAddress.clear();
        mWorldName.clear();
        mCopyPrivate = false;
        mPortableCharacters = false;
        mInitializeCharacter = false;
        mBindAddress = "127.0.0.1";
        // Destroying a running async future would block the game thread.
        if (mPreparation.valid())
            mCancelled = std::move(mPreparation);
    }

    void Session::prepareConnection()
    {
        if (!mPreparation.valid())
        {
            Content::Config config{ mContent, mCell, mPort, mWorldId, {}, {}, mAdditionalCells };
            config.mNormaliseRaceSpeed = mNormaliseRaceSpeed;
            mLoadStatus = std::make_shared<std::atomic<Content::LoadStatus>>();
            mPreparation = std::async(std::launch::async,
                [config = std::move(config), status = mLoadStatus,
                    userData = mUserData, vfs = mVfs, remote = !mDestination.mInvite.empty()] {
                    std::optional<AccountId> account;
                    if (!remote)
                        account = loadOrCreateAccountId(userData);
                    if (config.mCell.empty())
                        return PreparedContent{ account, Content::prepare(config.mContent), {} };
                    auto world = Content::loadWorld(config, vfs,
                        [status](Content::LoadStatus value) { status->store(value); });
                    return PreparedContent{ account, { world.fingerprint(), world.scripts() }, std::move(world) };
                });
            return;
        }
        if (mPreparation.wait_for(0s) != std::future_status::ready)
            return;

        auto content = mPreparation.get();
        if (!mTransport)
            mTransport.emplace();
        if (content.mWorld)
        {
            WorldSave save{ mUserData, { mContent, mCell, mPort, mWorldId, {}, {}, mAdditionalCells } };
            save.mInitializeCharacter = mInitializeCharacter;
            if (mPlayRequest && mPlayRequest->mSnapshot)
            {
                save.mRestore = mPlayRequest;
                save.mOwner = content.mAccount;
            }
            save.mConfig.mWorldName = mWorldName;
            save.mConfig.mCopyPrivate = mCopyPrivate;
            save.mConfig.mPortableCharacters = mPortableCharacters;
            mServer.emplace(*mTransport, mPort, std::move(content.mWorld), std::move(save), mSinglePlayer, mBindAddress);
        }
        mLoadStatus->store({ Content::LoadStage::Player });
        mScripts = std::move(content.mManifest.mScripts);
        const auto local = mServer
            ? mServer->connectLocal([this](std::uint32_t sequence) { mClient->travelStarting(sequence); })
            : 0;
        mClient.emplace(*mTransport, mPort, makeHello(content.mManifest.mFingerprint, content.mAccount),
            mSelection != Selection::Automatic, local, std::move(mDestination));
        mClient->world()->mRecords = mScripts->mRecords;
    }

    std::optional<Session::Event> Session::poll(double frameDuration, bool pauseRequested)
    {
        if (mDisconnectReason)
        {
            mFailureCode = classifyFailure(*mDisconnectReason);
            Event event{ Event::Type::Disconnected, std::move(*mDisconnectReason) };
            close();
            return event;
        }
        // Only one content scan may run at a time, even on rapid retries.
        if (mCancelled.valid())
        {
            if (mCancelled.wait_for(0s) != std::future_status::ready)
                return {};
            mCancelled = {};
        }
        if (mPort == 0 && !mSinglePlayer)
            return {};

        try
        {
            if (!mClient)
            {
                prepareConnection();
                return {};
            }

            mTransport->poll();
            // The title may be playing an intro after admission. Keep the connection alive
            // without advancing either simulation or consuming the first gameplay events.
            if (mServer && mSinglePlayer && !enteringWorld())
                mServer->pollBeforeEntry();
            else if (mSinglePlayer)
            {
                // Paused UI and portal handoffs still need request processing when input was skipped.
                if (!std::exchange(mAdvancedLocally, false))
                {
                    mClient->flushRequests();
                    mServer->advanceLocal(frameDuration, std::nullopt, 0, pauseRequested);
                }
            }
            else if (mServer)
                mServer->poll();
            mClient->poll();
            if (mPortableGuest && mClient->connected())
                receiveCharacter();
            if (waitingForEntry())
                return {};
            if (mClient->choosingCharacter() && mSelection != Selection::Choosing)
            {
                const bool rejected = mSelection == Selection::WaitingForAssignment;
                if (mPlayRequest)
                {
                    if (rejected)
                        throw std::runtime_error("Character selection rejected");
                    if (mPlayRequest->mCharacter)
                        selectCharacter(*mPlayRequest->mCharacter);
                    else
                        createCharacter(mPlayRequest->mNewName);
                    return {};
                }
                mSelection = Selection::Choosing;
                return Event{ rejected ? Event::Type::CharacterRejected : Event::Type::CharactersReady, {} };
            }
            if (!mConnected && mClient->connected())
            {
                const auto assignment = mClient->assignment();
                if (!assignment)
                    throw std::runtime_error("Multiplayer session requires a world assignment");
                if (mCast)
                    mClient->world()->mCast = mCast;
                mClient->world()->mClientRaycast = mClientRaycast;
                mClientRuntime.emplace(std::move(mScripts), assignment->mWorld, assignment->mCharacter, mApplication,
                    mSinglePlayer ? SessionMode::Private : SessionMode::Multiplayer, mClient->world());
                mConnected = true;
                return Event{ Event::Type::Connected, {} };
            }
            if (mClientRuntime)
            {
                while (const auto result = mClient->takeActivationResult())
                {
                    if (result->mFailure != LuaV2::ActivationFailure::None)
                        Log(Debug::Verbose) << "Activation " << result->mSequence << " target " << result->mTarget
                            << " rejected: " << LuaV2::failureName(result->mFailure);
                    mClientRuntime->activation().resolved(
                        std::to_string(result->mTarget), result->mDecision, result->mFailure);
                }
                mClientRuntime->step(frameDuration);
                if (!mEnterWorld)
                {
                    if (const auto movement = takeMovementRequest())
                        submitMovement(*movement);
                }
                if (const auto target = mClientRuntime->takeActivationRequest();
                    target && !mClient->requestActivation(*target))
                    mClientRuntime->activation().resolved(*target, LuaV2::ActivationDecision::Reject, LuaV2::ActivationFailure::Unavailable);
            }
        }
        catch (const std::exception& e)
        {
            mFailureCode = classifyFailure(e.what());
            const auto type = mConnected ? Event::Type::Disconnected : Event::Type::ConnectionFailed;
            close();
            return Event{ type, e.what() };
        }
        return {};
    }
}
