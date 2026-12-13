#include <components/lua/configuration.hpp>
#include <components/network/scripting/bundle.hpp>
#include <components/network/session.hpp>

#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

namespace
{
    using namespace Network;
    using namespace std::chrono_literals;

    class ScriptOutput
    {
    public:
        ScriptOutput()
            : mPrevious(std::cout.rdbuf(mText.rdbuf()))
        {
        }

        ~ScriptOutput() { std::cout.rdbuf(mPrevious); }

        void expect(std::string_view message) const
        {
            if (mText.view().find(message) == std::string_view::npos)
                throw std::runtime_error("Missing Luau output: " + std::string(message) + "\n" + mText.str());
        }

        void clear() { mText.str(""); }

    private:
        std::ostringstream mText;
        std::streambuf* mPrevious;
    };

    void writeFile(const std::filesystem::path& path, std::string_view text)
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream.exceptions(std::ios::badbit | std::ios::failbit);
        stream << text;
    }

    void verifyInvalidDeclaration(const std::filesystem::path& manifest, std::string_view declaration)
    {
        Scripting::Bundle bundle;
        try
        {
            Scripting::addDeclarations(bundle, manifest, declaration);
        }
        catch (const std::invalid_argument&)
        {
            return;
        }
        throw std::runtime_error("Accepted invalid declaration: " + std::string(declaration));
    }

    void verifyStartupFailure(std::string_view source, std::string_view expected)
    {
        auto bundle = std::make_shared<Scripting::Bundle>();
        bundle->mSources.push_back({ LuaUtil::MultiplayerScript::Server, "invalid.v2.lua", std::string(source) });
        try
        {
            Scripting::Runtime runtime(bundle, WorldId::generate());
        }
        catch (const std::exception& error)
        {
            if (std::string_view(error.what()).find(expected) == std::string_view::npos)
                throw;
            return;
        }
        throw std::runtime_error("Unexpected script startup success");
    }

    void waitForEvent(Session& session, Session::Event::Type expected)
    {
        const auto deadline = std::chrono::steady_clock::now() + 4s;
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (const auto event = session.poll(0.025))
            {
                if (event->mType != expected)
                    throw std::runtime_error("Unexpected script session event: " + event->mReason);
                return;
            }
            std::this_thread::sleep_for(2ms);
        }
        throw std::runtime_error("Script session timed out");
    }
}

void verifyMultiplayerScripts(Network::Content::Config config)
{
    using namespace Network;
    using Event = Session::Event::Type;

    const std::filesystem::path root = "network-test-scripts";
    std::filesystem::create_directories(root / "scripts");
    const auto manifest = root / "test.omwscripts";
    constexpr auto declarations = R"(MENU: menu.v2.lua
SERVER: scripts/server.v2.lua
CLIENT: scripts/client.v2.lua
SHARED: scripts/shared.lua
)";
    writeFile(manifest, declarations);
    config.mContent.push_back(manifest);
    verifyInvalidDeclaration(manifest, "SERVER: ../outside.v2.lua");
    verifyInvalidDeclaration(manifest, "CLIENT: legacy.lua");
    verifyInvalidDeclaration(manifest, "SHARED: scripts/server.v2.lua");
    ESM::LuaScriptsCfg legacy;
    LuaUtil::parseOMWScripts(legacy, declarations);
    if (legacy.mScripts.size() != 1 || legacy.mScripts.front().mFlags != ESM::LuaScriptCfg::sMenu)
        throw std::runtime_error("Multiplayer entry points leaked into legacy script IDs");

    writeFile(root / "scripts/server.v2.lua", R"(
        local Services = OpenMW.Services
        local Multiplayer = Services.MultiplayerService
        assert(Multiplayer.Role == "Server" and Multiplayer.CharacterId == nil)
        assert(Services.RunService.PreRender == nil and OpenMW.Events == nil)
        assert(Services.ContentService.HasFile("WORLD.ESM"))
        local data = require("scripts.shared")
        assert(data == require("scripts.shared") and data.role == nil)
        data.role = "Server"

        Services.RunService.Heartbeat:Connect(function()
            error("intentional listener failure")
        end)
        local connection
        connection = Services.RunService.Heartbeat:Connect(function(dt)
            assert(dt == 0.05)
            connection:Disconnect()
            print("tick")
        end)
        Multiplayer.PlayerJoined:Connect(function(id)
            print("joined", id)
        end)
        Multiplayer.PlayerLeft:Connect(function(id)
            print("left", id)
        end)
        Multiplayer.Stopping:Connect(function()
            print("stopped", Multiplayer.WorldId, data.role)
        end)
    )");
    writeFile(root / "scripts/client.v2.lua", R"(
        local Services = OpenMW.Services
        local Multiplayer = Services.MultiplayerService
        assert(Multiplayer.Role == "Client" and Multiplayer.CharacterId ~= nil)
        assert(Multiplayer.PlayerJoined == nil and Multiplayer.PlayerLeft == nil)
        assert(Services.RunService.Heartbeat == nil)
        assert(Services.RunService.PreRender == OpenMW.Events.OnFrame)
        local data = require("scripts.shared")
        assert(data.role == nil)
        data.role = "Client"

        local other
        Services.RunService.PreRender:Connect(function(dt)
            assert(dt == 0.025)
            other:Disconnect()
            print("frame", Multiplayer.CharacterId)
        end)
        other = OpenMW.Events.OnFrame:Connect(function()
            data.role = "unexpected"
        end)
        Multiplayer.Stopping:Connect(function()
            print("stopped", Multiplayer.WorldId, data.role)
        end)
    )");
    const auto module = root / "scripts/shared.lua";
    writeFile(module, "return {}");
    const auto before = Content::fingerprint(config.mContent);
    writeFile(module, R"(
        assert(OpenMW.UI == nil and OpenMW.Services.MenuService == nil)
        assert(OpenMW.Services.NetworkService == nil and OpenMW.Services.VFSService == nil)
        assert(os == nil and io == nil and debug == nil and loadstring == nil and getfenv == nil)
        assert(not pcall(require, "openmw.core"))
        assert(not pcall(require, "scripts.server.v2"))
        assert(not pcall(require, "scripts.shared"))
        assert(not pcall(rawset, OpenMW.Services.MultiplayerService, "Role", "fake"))
        return {}
    )");
    if (before == Content::fingerprint(config.mContent))
        throw std::runtime_error("Shared source was omitted from the manifest");

    verifyStartupFailure("error('startup failed')", "startup failed");
    verifyStartupFailure("while true do end", "instruction limit");
    verifyStartupFailure("local b = buffer.create(64000000)", "memory");

    ScriptOutput output;
    Session session(config.mContent, root);
    std::optional<WorldId> world;
    for (int i = 0; i < 2; ++i)
    {
        output.clear();
        session.host(config.mPort, config.mCell, world, true);
        waitForEvent(session, Event::CharactersReady);
        output.expect("intentional listener failure");
        output.expect("[Luau Server] tick");
        if (world)
            session.selectCharacter(session.characters().front().mId);
        else
            session.createCharacter("Test");
        waitForEvent(session, Event::Connected);
        const auto assignment = session.assignment().value();
        world = assignment.mWorld;
        const auto id = assignment.mCharacter.toString();
        if (session.poll(0.025))
            throw std::runtime_error("Unexpected event during first client frame");
        session.disconnect();
        waitForEvent(session, Event::Disconnected);
        output.expect("[Luau Server] joined\t" + id);
        output.expect("[Luau Client] frame\t" + id);
        output.expect("[Luau Server] left\t" + id);
        output.expect("[Luau Server] stopped\t" + world->toString() + "\tServer");
        output.expect("[Luau Client] stopped\t" + world->toString() + "\tClient");
    }
}
