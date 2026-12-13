#include "session.hpp"

#include <chrono>
#include <utility>

namespace Network
{
    using namespace std::chrono_literals;

    Session::Session(std::vector<std::filesystem::path> content, std::filesystem::path userData)
        : mContent(std::move(content))
        , mUserData(std::move(userData))
    {
    }

    void Session::host(std::uint16_t port, std::string cell, std::optional<WorldId> worldId, bool chooseCharacter)
    {
        if (cell.empty())
            throw std::invalid_argument("Hosting requires an interior cell name");
        start(port, std::move(cell), chooseCharacter);
        mWorldId = worldId;
    }

    void Session::join(std::string_view address, std::uint16_t port, bool chooseCharacter)
    {
        if (address != "127.0.0.1" && address != "localhost")
            throw std::invalid_argument("Only loopback connections are supported");
        start(port, {}, chooseCharacter);
    }

    void Session::start(std::uint16_t port, std::string cell, bool chooseCharacter)
    {
        if (mPort != 0)
            throw std::logic_error("Disconnect before starting another network session");
        if (port == 0 || mContent.empty())
            throw std::invalid_argument("A network session requires a port and loaded content");
        mSelection = chooseCharacter ? Selection::WaitingForList : Selection::Automatic;
        mPort = port;
        mCell = std::move(cell);
    }

    std::span<const Character> Session::characters() const
    {
        if (!mClient || mSelection == Selection::Automatic)
            return {};
        return mClient->characters();
    }

    Client& Session::selectingClient()
    {
        if (mDisconnectRequested || !mClient || !mClient->choosingCharacter())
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
        selectingClient().selectCharacter(id);
        mSelection = Selection::WaitingForAssignment;
    }

    void Session::disconnect()
    {
        mDisconnectRequested = mPort != 0;
    }

    void Session::close()
    {
        mClientRuntime.reset();
        mScripts.reset();
        mClient.reset();
        mServer.reset();
        mConnected = false;
        mDisconnectRequested = false;
        mPort = 0;
        mWorldId.reset();
        // Destroying a running async future would block the game thread.
        if (mPreparation.valid())
            mCancelled = std::move(mPreparation);
    }

    void Session::prepareConnection()
    {
        if (!mPreparation.valid())
        {
            mPreparation = std::async(
                std::launch::async, [config = Content::Config{ mContent, mCell, mPort }, userData = mUserData] {
                    const auto account = loadOrCreateAccountId(userData);
                    if (config.mCell.empty())
                        return PreparedContent{ account, Content::prepare(config.mContent), {} };
                    auto world = Content::loadWorld(config);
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
            mServer.emplace(*mTransport, mPort, std::move(content.mWorld),
                WorldSave{ mUserData, { mContent, mCell, mPort, mWorldId } });
        mScripts = std::move(content.mManifest.mScripts);
        mClient.emplace(*mTransport, mPort, makeHello(content.mManifest.mFingerprint, content.mAccount),
            mSelection != Selection::Automatic);
    }

    std::optional<Session::Event> Session::poll(double frameDuration)
    {
        if (mDisconnectRequested)
        {
            close();
            return Event{ Event::Type::Disconnected, "Disconnected by client" };
        }
        // Only one content scan may run at a time, even on rapid retries.
        if (mCancelled.valid())
        {
            if (mCancelled.wait_for(0s) != std::future_status::ready)
                return {};
            mCancelled = {};
        }
        if (mPort == 0)
            return {};

        try
        {
            if (!mClient)
            {
                prepareConnection();
                return {};
            }

            mTransport->poll();
            if (mServer)
                mServer->poll();
            mClient->poll();
            if (mClient->choosingCharacter() && mSelection != Selection::Choosing)
            {
                const bool rejected = mSelection == Selection::WaitingForAssignment;
                mSelection = Selection::Choosing;
                return Event{ rejected ? Event::Type::CharacterRejected : Event::Type::CharactersReady, {} };
            }
            if (!mConnected && mClient->connected())
            {
                const auto assignment = mClient->assignment();
                if (!assignment)
                    throw std::runtime_error("Multiplayer session requires a world assignment");
                mClientRuntime.emplace(std::move(mScripts), assignment->mWorld, assignment->mCharacter);
                mConnected = true;
                return Event{ Event::Type::Connected, {} };
            }
            if (mClientRuntime)
                mClientRuntime->step(frameDuration);
        }
        catch (const std::exception& e)
        {
            const auto type = mConnected ? Event::Type::Disconnected : Event::Type::ConnectionFailed;
            close();
            return Event{ type, e.what() };
        }
        return {};
    }
}
