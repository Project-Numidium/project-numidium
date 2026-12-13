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

    void Session::host(std::uint16_t port, std::string cell, std::optional<WorldId> worldId)
    {
        if (cell.empty())
            throw std::invalid_argument("Hosting requires an interior cell name");
        start(port, std::move(cell));
        mWorldId = worldId;
    }

    void Session::join(std::string_view address, std::uint16_t port)
    {
        if (address != "127.0.0.1" && address != "localhost")
            throw std::invalid_argument("Only loopback connections are supported");
        start(port, {});
    }

    void Session::start(std::uint16_t port, std::string cell)
    {
        if (mPort != 0)
            throw std::logic_error("Disconnect before starting another network session");
        if (port == 0 || mContent.empty())
            throw std::invalid_argument("A network session requires a port and loaded content");
        mPort = port;
        mCell = std::move(cell);
    }

    void Session::disconnect()
    {
        mDisconnectRequested = mPort != 0;
    }

    void Session::close()
    {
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
                        return PreparedContent{ account, Content::fingerprint(config.mContent), {} };
                    auto world = Content::loadWorld(config);
                    return PreparedContent{ account, world.fingerprint(), std::move(world) };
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
        mClient.emplace(*mTransport, mPort, makeHello(content.mFingerprint, content.mAccount));
    }

    std::optional<Session::Event> Session::poll()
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
            if (!mConnected && mClient->connected())
            {
                mConnected = true;
                return Event{ Event::Type::Connected, {} };
            }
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
