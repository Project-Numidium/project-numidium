#include <components/lua/configuration.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/inventory.hpp>
#include <components/luav2/worldbindings.hpp>
#include <components/network/session.hpp>
#include <components/mwscript/runtime.hpp>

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

        bool contains(std::string_view message) const { return mText.view().find(message) != std::string_view::npos; }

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

    void verifyPrivateWorlds()
    {
        using namespace LuaV2;
        Runtime application(Role::Client, std::make_shared<Bundle>());
        application.start();
        auto bundle = std::make_shared<Bundle>();
        bundle->mSources = {
            { ScriptKind::Server, "server.v2.lua", R"(
                local session = Numidium.Services.MultiplayerService
                local run = Numidium.Services.RunService
                assert(session.IsPrivate and run.Role == 'Server' and Numidium.UI == nil)
                session.PlayerJoined:Connect(function(id) print('join ' .. id) end)
                session.PlayerLeft:Connect(function(id) print('leave ' .. id) end)
                run.Heartbeat:Connect(function(dt)
                    assert(dt == 0.125)
                    print('step')
                end)
                run.Stopping:Connect(function() print('server stop') end)
            )",
                "test" },
            { ScriptKind::Client, "client.v2.lua", R"(
                local session = Numidium.Services.MultiplayerService
                local run = Numidium.Services.RunService
                assert(session.IsPrivate and run.Role == 'Client' and not run.Heartbeat)
                print('assignment ' .. session.WorldId .. ' ' .. session.CharacterId)
                run.PreRender:Connect(function() print('render') end)
                run.Stopping:Connect(function() print('client stop') end)
            )",
                "test" },
        };

        std::ostringstream output;
        struct RestoreOutput
        {
            std::streambuf* mPrevious;
            ~RestoreOutput() { std::cout.rdbuf(mPrevious); }
        } restore{ std::cout.rdbuf(output.rdbuf()) };

        WorldSession world({}, 1, {}, bundle);
        const auto characterId = CharacterId::generate();
        world.startObjects();
        {
            SessionScripts loading(world, SessionMode::Private);
        }
        for (int i = 0; i < 2; ++i)
        {
            world.startObjects();
            SessionScripts server(world, SessionMode::Private);
            server.playerJoined(characterId);
            {
                auto replica = std::make_shared<LuaV2::World>();
                replica->put({ .mId = "simulation", .mName = "Simulation" });
                SessionScripts client(bundle, world.identity().mId, characterId, &application, SessionMode::Private, replica);
                server.step(0.125);
                client.step(0.125);
                client.step(0.125); // Presentation continues during pause.
            }
            server.playerLeft(characterId);
        }
        application.step(1);

        std::string_view log = output.view();
        const auto expect = [&](std::string_view message) {
            const auto next = log.find("[Luau ");
            if (next == std::string_view::npos || !log.substr(next).starts_with(message))
                throw std::runtime_error("Expected " + std::string(message) + " in " + output.str());
            log.remove_prefix(next + message.size());
        };
        expect("[Luau Server] server stop");
        const auto character = characterId.toString();
        for (int i = 0; i < 2; ++i)
        {
            expect("[Luau Server] join " + character);
            expect("[Luau Client] assignment " + world.identity().mId.toString() + " " + character);
            expect("[Luau Server] step");
            expect("[Luau Client] render");
            expect("[Luau Client] render");
            expect("[Luau Client] client stop");
            expect("[Luau Server] leave " + character);
            expect("[Luau Server] server stop");
        }
        if (log.find("[Luau ") != std::string_view::npos)
            throw std::runtime_error("A retired private scope still received events");
    }

    void verifyServerMWScript()
    {
        using namespace LuaV2;
        auto scripts = std::make_shared<Bundle>();
        scripts->mContentNames.push_back("Morrowind.esm");
        scripts->mSources.push_back({ ScriptKind::Server, "scope.v2.lua", R"(
            local service = assert(Numidium.Services.MWScriptService)
            local journal = assert(Numidium.Morrowind.Journal)
            journal.QuestChanged:Connect(function(actor, id, stage, previous)
                assert(id == "visitors" and journal.GetIndex(actor, "Visitors") == stage)
                assert((previous or 0) == stage - 1)
                actor:SetAttribute("QuestEvents", (actor:GetAttribute("QuestEvents") or 0) + 1, true)
            end)
            service:SetGlobalScope("personal", "Character")
            service:SetGlobalScope("speechstate", "Character")
            Numidium.Services.InteractionService.InteractionEnded:Connect(function(player, targetId)
                player:SetAttribute("LastInteraction", targetId, true)
                player:SetAttribute("ClosedCount", (player:GetAttribute("ClosedCount") or 0) + 1, true)
            end)
            Numidium.Services.InteractionService:RegisterActivationRule(function(player, target, action, page, speech)
                if player.Id == "player:1" and target.Id == "bell1" then
                    if action == "Activate" and page and page.Prompt == "Message" then
                        return true
                    end

                    if action == "Open" and speech and speech.File == "test.wav" then
                        return false
                    end
                end
            end)
            service:SetScriptScope("meeting", "CharacterObject")
            service:SetScriptScope("intercept", "CharacterObject")
            service:RegisterFunction("Random", function(context, bound)
                assert(bound == 8 and context.Owner == context.Target)
                local visits = context:GetLocal("visitsHere")
                context:SetLocal("visitsHere", visits)
                assert(context:GetGlobal("personal") >= visits)
                return 3
            end)
        )", "test" });

        MWScriptServer::Catalog content;
        content.mRecords.insert("remoteanchor");
        content.mGlobals["separation"] = { 'f', 0 };
        content.mGlobals["personal"] = { 's', 0 };
        content.mGlobals["speechstate"] = { 's', -1 };
        content.mGlobals["visits"] = { 's', 0 };
        content.mAttachments["blade"] = "intercept";
        content.mScripts["intercept"] = R"(begin intercept
short PCSkipEquip
short OnPCEquip
short handled
if ( OnPCEquip == 1 )
    set handled to handled + 1
    set OnPCEquip to 0
    set PCSkipEquip to 0
endif
end
)";
        content.mAttachments["bell"] = "meeting";
        content.mScripts["meeting"] = R"(begin meeting
short visitsHere
if ( OnActivate == 0 )
    return
endif
set separation to GetDistance "remoteanchor"
if ( Random 8 == 3 )
    set visitsHere to visitsHere + 1
    set visits to visits + 1
    set personal to personal + visitsHere
    Journal "Visitors", visitsHere
    MessageBox "Ready?", "Yes", "No"
endif
end
)";

        auto graph = std::make_shared<World>();
        const auto clock = graph->put({ .mId = "simulation" });
        graph->put({ .mId = "cell:Test", .mKind = Kind::Cell });
        graph->mPlacementsForRecord = [](std::string_view name) {
            return name == "remoteanchor" ? std::vector<std::uint32_t>{ 93 } : std::vector<std::uint32_t>{};
        };
        graph->mReadPlacement = [](std::uint32_t id) -> std::optional<ReferenceSnapshot> {
            if (id != 93)
                return {};
            return ReferenceSnapshot{ "93", "remoteanchor", "cell:Test", "cell:Test", { 3, 4, 12 } };
        };
        auto bell = graph->put({ .mId = "bell1", .mKind = Kind::Activator, .mParent = "cell:Test",
            .mRecord = "record:bell" });
        InventoryCatalog catalog;
        graph->mActivationDistance = 100;
        InventorySystem inventory(*graph, catalog);
        graph->mInventorySystem = &inventory;
        Runtime runtime(Role::Server, scripts);
        auto& view = runtime.bindWorld(graph, {});
        MWScriptServer::Runtime interpreter(content, view, runtime, false);
        runtime.start();
        for (const auto id : { std::string("1"), std::string("2") })
        {
            graph->put({ .mId = "actor:" + id, .mKind = Kind::Actor, .mParent = "cell:Test",
                .mNetworkId = static_cast<std::uint32_t>(std::stoul(id)) });
            graph->addPlayer("player:" + id, id, "actor:" + id, id);
        }
        const auto first = graph->find("player:1");
        const auto second = graph->find("player:2");
        const auto observer = graph->find(first->mState.mActor);
        const auto guest = graph->find(second->mState.mActor);
        auto& access = graph->mReplication.mPolicies["93"];
        access.mVisibility[first->mState.mCharacter] = false;
        if (graph->lookupReference("93", observer) || !graph->lookupReference("93", guest))
            throw std::runtime_error("Inactive reference ignored per-character visibility");
        const auto moved = graph->put({ .mId = "93", .mKind = Kind::Activator, .mParent = "cell:Other",
            .mRecord = "record:remoteanchor", .mPosition = { 30, 40, 50 } });
        const auto visible = graph->lookupReference("93", guest);
        if (graph->lookupReference("93", observer) || !visible || visible->mCell != "cell:Other"
            || visible->mPosition != moved->mState.mPosition)
            throw std::runtime_error("Reference lookup fell back to a hidden or stale placement");
        graph->remove("93");
        graph->mReplication.mPolicies.erase("93");
        // A reader may only request pages for its own authenticated character.
        auto& privatePages = graph->find(first->mState.mActor)->pages().mPortable;
        privatePages["Morrowind.Journal/History/0"] = Persistence::Value{ Persistence::Value::Array{
            Persistence::Value{ Persistence::Value::Map{ { "Text", Persistence::Value{ std::string(8500, 'x') } } } } } };
        privatePages["Morrowind.Journal/Count"] = Persistence::Value{ 1. };
        const auto& messages = graph->mReplication.mOutgoing;
        view.dispatchRemote({ "Numidium.Journal", { 0., 1. }, second->mState.mId });
        if (messages.empty() || messages.back().mPlayer != second->mState.mId
            || messages.back().mArguments.size() != 1 || std::get<double>(messages.back().mArguments[0]) != 0.)
            throw std::runtime_error("Journal history leaked to another character");
        const auto start = messages.size();
        view.dispatchRemote({ "Numidium.Journal", { 0., 1. }, first->mState.mId });
        if (messages.size() != start + 4)
            throw std::runtime_error("Unexpected private page batch size");
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto& part = messages[start + i];
            if (part.mPlayer != first->mState.mId || part.mArguments.size() != 8
                || std::get<double>(part.mArguments.at(2)) != 1 + i * 2048)
                throw std::runtime_error("Invalid journal fragment");
        }
        view.dispatchRemote({ "Numidium.Journal", { 0., 8193. }, first->mState.mId });
        if (messages.back().mPlayer != first->mState.mId || messages.back().mArguments.size() != 5
            || std::get<double>(messages.back().mArguments.at(2)) != 8193.)
            throw std::runtime_error("Failed to resume a fragmented journal page");
        interpreter.joined(first);
        interpreter.joined(second);
        interpreter.step(0.05);
        const auto ring = [&](const auto& player) {
            if (!interpreter.activate(player, bell) || !player->mState.mInteraction)
                throw std::runtime_error("Script failed to handle activation");
            return player->mState.mInteraction->mRevision;
        };
        const auto revision = ring(first);
        if (graph->mReadGlobal(first, "separation") != 13 || graph->find("93"))
            throw std::runtime_error("MWScript failed to measure an uninstantiated reference");
        if (second->mState.mInteraction)
            throw std::runtime_error("Leaked personal MWScript prompt");
        const auto other = ring(second);
        interpreter.respond(second, { revision, 1 });
        if (!second->mState.mInteraction || second->mState.mInteraction->mRevision != other)
            throw std::runtime_error("Accepted another player's answer");
        interpreter.respond(first, { revision, 2 });
        ring(first);
        if (graph->find("actor:1")->mState.mAttributes.at("QuestEvents") != Value(2.)
            || graph->find("actor:2")->mState.mAttributes.at("QuestEvents") != Value(1.))
            throw std::runtime_error("Quest changes did not follow the acting character");
        const auto& one = graph->find("actor:1")->mMechanics;
        const auto& two = graph->find("actor:2")->mMechanics;
        if (one.at("MWScript").at("var/personal") != Value(3.0)
            || two.at("MWScript").at("var/personal") != Value(1.0)
            || one.at("MWJournal").at("visitors") != Value(2.0)
            || two.at("MWJournal").at("visitors") != Value(1.0)
            || clock->mMechanics.at("MWScript").at("var/visits") != Value(3.0))
            throw std::runtime_error("MWScript object, character or global state mixed across players");
        interpreter.respond(first, { first->mState.mInteraction->mRevision, 1 });
        if (!interpreter.result(first, bell, R"(Say "test.wav", "Listen")") || first->mState.mInteraction
            || !first->mState.mSpeech || first->mState.mSpeech->mSpeaker != bell->mState.mId)
            throw std::runtime_error("Say blocked interaction or lost the identity of the speaker");
        const auto speech = first->mState.mSpeech;
        const auto checkSpeech = [&](const auto& player, const auto& speaker, double expected) {
            if (!interpreter.result(player, speaker, "set speechstate to ( MenuMode * 2 + SayDone )")
                || graph->find(player->mState.mActor)->mMechanics.at("MWScript").at("var/speechstate") != Value(expected))
                throw std::runtime_error("MenuMode and SayDone must track the listening player and speaker separately");
        };
        checkSpeech(first, bell, 0);
        checkSpeech(first, graph->find("actor:1"), 1);
        checkSpeech(second, bell, 3);

        const auto question = ring(first);
        checkSpeech(first, bell, 2);
        if (!graph->allowsActivation(first, bell, "Activate") || graph->allowsActivation(second, bell, "Activate")
            || graph->allowsActivation(first, bell, "Pickup"))
            throw std::runtime_error("Activation exception escaped its player or action");
        const auto& events = graph->mReplication.mOutgoing;
        if (!interpreter.result(first, bell, R"(MessageBox "Notice")") || events.empty()
            || events.back().mName != "Numidium.Notification" || events.back().mPlayer != first->mState.mId
            || std::get<std::string>(events.back().mArguments.at(0)) != "Notice"
            || first->mState.mSpeech != speech || !first->mState.mInteraction
            || first->mState.mInteraction->mRevision != question)
            throw std::runtime_error("Private notification displaced speech or a blocking question");
        interpreter.respond(first, { question, 1 });
        runtime.dispatchWorldEvents();
        if (first->mState.mAttributes.at("LastInteraction") != Value(std::string("mwscript:Message"))
            || first->mState.mAttributes.at("ClosedCount") != Value(3.)
            || second->mState.mAttributes.contains("ClosedCount"))
            throw std::runtime_error("InteractionEnded lost a prompt closure or reported another player's active prompt");
        checkSpeech(first, bell, 0);
        if (graph->allowsActivation(first, bell, "Open") || !graph->allowsActivation(first, bell, "Pickup"))
            throw std::runtime_error("Speech override or default activation rule failed");
        inventory.addActor("actor:1", "record:player", true);
        const auto blade = inventory.place({ .mId = "blade1", .mKind = Kind::Weapon, .mParent = "inventory:actor:1",
            .mRecord = "record:blade",
            .mStack = ItemStack{ .mLegacy = { .mCondition = 10, .mScript = "intercept", .mType = 0 } } });
        const InventoryRequest use{ InventoryAction::Use, "blade1", {}, "CarriedRight", 1, blade->mState.mRevision };
        if (!interpreter.objectLocal(first, blade, "PCSkipEquip", 1.)
            || !inventory.execute("actor:1", use, false) || !blade->mState.mStack->mSlot.empty()
            || blade->mState.mRevision != use.mRevision || interpreter.objectLocal(first, blade, "onpcequip") != 1.
            || interpreter.objectLocal(second, blade, "onpcequip") != 0.)
            throw std::runtime_error("PCSkipEquip did not intercept Use for just the requesting player");
        interpreter.step(0.05);
        if (interpreter.objectLocal(first, blade, "handled") != 1. || !inventory.execute("actor:1", use, false)
            || blade->mState.mStack->mSlot != "CarriedRight")
            throw std::runtime_error("Clearing PCSkipEquip failed to restore normal equip behavior");
        std::cout << "Verified server MWScript conditions, overrides, personal prompts and shared state.\n";
    }

    void verifyInvalidDeclaration(const std::filesystem::path& manifest, std::string_view declaration)
    {
        LuaV2::Bundle bundle;
        try
        {
            LuaV2::addDeclarations(bundle, manifest, declaration);
        }
        catch (const std::invalid_argument&)
        {
            return;
        }
        throw std::runtime_error("Accepted invalid declaration: " + std::string(declaration));
    }

    void verifySourceVisibility(const Content::Config& config, const std::filesystem::path& root)
    {
        const auto clientOnly = Content::prepare(config.mContent);
        if (clientOnly.mScripts->hasEntry(LuaV2::Role::Server) || clientOnly.mScripts->mSources.size() != 3)
            throw std::runtime_error("Private server source was loaded for a joining client");

        const auto rules = root / "scripts/rules.lua";
        writeFile(rules, "return 1");
        const auto original = Content::loadWorld(config);
        writeFile(rules, "return 2");
        const auto changed = Content::loadWorld(config);
        if (original.fingerprint() != clientOnly.mFingerprint || changed.fingerprint() != clientOnly.mFingerprint)
            throw std::runtime_error("Joining client requires private server code");
        if (original.saveFingerprint() == changed.saveFingerprint())
            throw std::runtime_error("Private server source was omitted from the saved world fingerprint");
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
    verifyPrivateWorlds();
    verifyServerMWScript();

    const std::filesystem::path root = "network-test-scripts";
    std::filesystem::create_directories(root / "scripts");
    const auto manifest = root / "test.nscripts";
    constexpr auto declarations = R"(MENU: menu.v2.lua
SERVER: scripts/server.v2.lua
SERVER_MODULE: scripts/rules.lua
CLIENT: scripts/client.v2.lua
CLIENT_MODULE: scripts/view.lua
SHARED: scripts/shared.lua
)";
    writeFile(manifest, declarations);
    config.mContent.push_back(manifest);
    verifyInvalidDeclaration(manifest, "SERVER: ../outside.v2.lua");
    verifyInvalidDeclaration(manifest, "CLIENT: legacy.lua");
    verifyInvalidDeclaration(manifest, "SHARED: scripts/server.v2.lua");
    verifyInvalidDeclaration(manifest, "CLIENT_MODULE: scripts/server.v2.lua");
    verifyInvalidDeclaration(manifest, "SERVER_MODULE: ../outside.lua");
    ESM::LuaScriptsCfg legacy;
    LuaUtil::parseNumidiumScripts(legacy, declarations);
    if (legacy.mScripts.size() != 1 || legacy.mScripts.front().mFlags != ESM::LuaScriptCfg::sMenu)
        throw std::runtime_error("Multiplayer entry points leaked into legacy script IDs");

    writeFile(root / "scripts/server.v2.lua", R"(
        local Services = Numidium.Services
        local Multiplayer = Services.MultiplayerService
        assert(not Multiplayer.IsPrivate and Services.RunService.Role == Multiplayer.Role)
        assert(require("scripts.rules") == 2 and not pcall(require, "scripts.view"))
        assert(Multiplayer.Role == "Server" and Multiplayer.CharacterId == nil)
        assert(Services.RunService.PreRender == nil and Numidium.Events == nil)
        assert(Services.ContentService.HasFile("WORLD.ESM"))
        local data = require("scripts.shared")
        assert(data == require("scripts.shared") and data.role == nil)
        data.role = "Server"

        local activation = Services.ActivationService
        assert(activation.Request == nil and activation.Resolved == nil)
        local world = Services.WorldService
        assert(not Services.PlayerControlService and not Services.InputActionService)
        local movement = Services.MovementService
        assert(not movement.Request)
        movement:RegisterValidator(function(id, input)
            local actor = world:GetObjectById(id)
            assert(actor == Services.PlayerService:GetPlayers()[1].Actor)
            assert(table.isfrozen(input))
            assert(not pcall(function()
                actor:SetAttribute("blocked", true)
            end))
            if input.Jump then
                print("movement vetoed")
                return false
            end
            assert(input.Sneak and input.Right == 1)
            return true
        end)
        local door = world:GetObjectById(tostring(0x01000009))
        assert(door:IsA("Door") and door:IsA("WorldObject") and door:IsA("Object"))
        assert(not door:IsA("Actor") and door.ClassName == "Door" and door.IsValid)
        assert(door.Parent == world:GetCells()[1] and door.Parent:GetChildren()[1] == door)
        assert(door.Record == Services.RecordService:GetRecord(door.Record.RecordId))
        assert(door.Record.Morrowind.OpenSoundId == "hinge open")
        assert(door.Record.Morrowind.CloseSoundId == "hinge close")
        assert(Services.PlayerService.LocalPlayer == nil and #Services.PlayerService:GetPlayers() == 0)
        assert(Numidium.Morrowind == nil)
        door:SetAttribute("private", "server")
        door:SetAttribute("hint", "public", true)
        door:SetAttribute("count", 2.5, true)
        door:SetAttribute("enabled", false, true)
        assert(not pcall(function()
            door.Parent = nil
        end))
        Services.PlayerService.PlayerAdded:Connect(function(player)
            assert(player.Character.Parent == player and player.Actor.Parent == door.Parent)
            door:SetAttribute("hint", "joined", true)
        end)
        local ping = Services.ReplicationService:CreateEvent("Ping")
        ping.OnServerEvent:Connect(function(sender, object, number)
            assert(sender.Actor and object == door and number == 123)
            door:SetAttribute("hint", "changed", true)
            ping:FireClient(sender, object, number + 1)
        end)
        local count = 0
        activation:RegisterHandler(function(request)
            assert(table.isfrozen(request) and request.Source == "Player")
            assert(request.Target == door)
            assert(request.TargetType == "Door" and request.TargetId == tostring(0x01000009))
            local actor = world:GetObjectById(request.ActorId)
            assert(actor:IsA("Actor") and request.CharacterId)
            assert(not pcall(function()
                door.IsOpen = not door.IsOpen
            end))
            count += 1
            print("validated", request.CharacterId)
            if count == 1 then
                return "Reject"
            end
        end)
        activation:RegisterHandler(function()
            if count == 2 then
                return "Handled"
            elseif count == 3 then
                error("intentional activation error")
            elseif count == 4 then
                return false
            end
            return "Standard"
        end)

        Services.RunService.Heartbeat:Connect(function()
            error("intentional listener failure")
        end)
        local connection
        connection = Services.RunService.Heartbeat:Connect(function(dt)
            assert(dt == 1 / 60)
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
        local Services = Numidium.Services
        local Multiplayer = Services.MultiplayerService
        assert(not Multiplayer.IsPrivate and Services.RunService.Role == Multiplayer.Role)
        assert(require("scripts.view") == 1 and not pcall(require, "scripts.rules"))
        assert(Multiplayer.Role == "Client" and Multiplayer.CharacterId ~= nil)
        assert(Multiplayer.PlayerJoined == nil and Multiplayer.PlayerLeft == nil)
        assert(Services.RunService.Heartbeat == nil)
        assert(Services.RunService.PreRender == Numidium.Events.OnFrame)
        local data = require("scripts.shared")
        assert(data.role == nil)
        data.role = "Client"

        local activation = Services.ActivationService
        assert(activation.RegisterHandler == nil)
        local target = tostring(0x01000009)
        local player = Services.PlayerService.LocalPlayer
        assert(player.Character.Id == Multiplayer.CharacterId and player.Actor:IsA("Actor"))
        assert(player == Services.PlayerService:GetPlayers()[1])
        local movement = Services.MovementService
        assert(not movement.RegisterValidator and not Services.PlayerControlService)
        local request = { Forward = 0, Right = 0/0, Run = true, Sneak = false, Jump = true }
        assert(not pcall(function() movement:Request(request) end))
        request.Right = 2
        assert(not pcall(function() movement:Request(request) end))
        request.Right = 1
        assert(movement:Request(request) and not movement:Request(request))
        local startX = player.Actor.Position.X
        player.Actor:GetPropertyChangedSignal("Position"):Connect(function()
            assert(player.Actor.Position.X == startX + math.floor(160 / 60))
            print("movement replicated")
        end)
        local door = Services.WorldService:GetObjectById(target)
        assert(door:GetAttribute("private") == nil and door:GetAttribute("hint") == "joined")
        activation.Activated:Connect(function(event)
            assert(table.isfrozen(event) and event.TargetId == target and event.ActorId == player.Actor.Id)
            assert(event.Record == door.Record and event.Record.Morrowind.OpenSoundId == "hinge open")
            if event.Action == "Open" or event.Action == "Close" then
                print("door sound event")
            end
        end)
        local replication = Services.ReplicationService
        assert(not replication.SetScope and not replication.CreateEvent)
        local ping = replication:GetEvent("Ping")
        assert(not ping.FireClient and not ping.OnServerEvent)
        ping.OnClientEvent:Connect(function(object, number)
            assert(object == door and number == 124)
            print("ping received")
        end)
        ping:FireServer(door, 123)
        assert(door:GetAttribute("count") == 2.5 and door:GetAttribute("enabled") == false)
        assert(not pcall(function()
            door:SetAttribute("hint", "spoof", true)
        end))
        assert(not pcall(function()
            door.IsOpen = not door.IsOpen
        end))
        local initial = door.IsOpen
        door:GetPropertyChangedSignal("IsOpen"):Connect(function()
            assert(door.IsOpen ~= initial)
            print("door changed")
        end)
        door:GetAttributeChangedSignal("hint"):Connect(function()
            assert(door:GetAttribute("hint") == "changed")
            print("attribute changed")
        end)
        local expected = { "Rejected", "Handled", "Rejected", "Rejected", "Applied" }
        local received = 0
        activation.Resolved:Connect(function(result)
            received += 1
            assert(table.isfrozen(result) and result.TargetId == target)
            assert(result.Result == expected[received])
            if received == #expected then
                assert(player.Actor.Position.X == startX)
                request.Jump = false
                request.Sneak = true
                assert(movement:Request(request))
                print("activation complete")
            else
                assert(activation:Request(target))
            end
        end)
        assert(activation:Request(target) and not activation:Request(target))

        local other
        Services.RunService.PreRender:Connect(function(dt)
            assert(dt == 0.025)
            other:Disconnect()
            print("frame", Multiplayer.CharacterId)
        end)
        other = Numidium.Events.OnFrame:Connect(function()
            data.role = "unexpected"
        end)
        Multiplayer.Stopping:Connect(function()
            print("stopped", Multiplayer.WorldId, data.role)
        end)
    )");
    writeFile(root / "scripts/view.lua", "return 1");
    const auto module = root / "scripts/shared.lua";
    writeFile(module, "return {}");
    const auto before = Content::fingerprint(config.mContent);
    writeFile(module, R"(
        assert(Numidium.UI == nil and Numidium.Services.MenuService == nil)
        assert(Numidium.Services.NetworkService == nil and Numidium.Services.VFSService == nil)
        assert(os == nil and io == nil and debug == nil and loadstring == nil and getfenv == nil)
        assert(not pcall(require, "numidium.core"))
        assert(not pcall(require, "scripts.server.v2"))
        assert(not pcall(require, "scripts.shared"))
        assert(not pcall(rawset, Numidium.Services.MultiplayerService, "Role", "fake"))
        return {}
    )");
    if (before == Content::fingerprint(config.mContent))
        throw std::runtime_error("Shared source was omitted from the manifest");

    verifySourceVisibility(config, root);

    ScriptOutput output;
    LuaV2::Runtime application(LuaV2::Role::Client, std::make_shared<LuaV2::Bundle>());
    application.start();
    Session session(config.mContent, root, &application);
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
        const auto deadline = std::chrono::steady_clock::now() + 4s;
        while ((!output.contains("[Luau Client] activation complete") || !output.contains("[Luau Client] door changed")
                   || !output.contains("[Luau Client] movement replicated"))
            && std::chrono::steady_clock::now() < deadline)
        {
            if (session.poll(0.025))
                throw std::runtime_error("Unexpected event during activation");
            std::this_thread::sleep_for(2ms);
        }
        output.expect("[Luau Server] validated\t" + id);
        output.expect("intentional activation error");
        output.expect("Expected Standard, Handled or Reject");
        output.expect("[Luau Server] movement vetoed");
        output.expect("[Luau Client] movement replicated");
        output.expect("[Luau Client] activation complete");
        output.expect("[Luau Client] door changed");
        output.expect("[Luau Client] door sound event");
        output.expect("[Luau Client] attribute changed");
        output.expect("[Luau Client] ping received");
        session.disconnect();
        waitForEvent(session, Event::Disconnected);
        output.expect("[Luau Server] joined\t" + id);
        output.expect("[Luau Client] frame\t" + id);
        output.expect("[Luau Server] left\t" + id);
        output.expect("[Luau Server] stopped\t" + world->toString() + "\tServer");
        output.expect("[Luau Client] stopped\t" + world->toString() + "\tClient");
    }

    // A failed SERVER entry must never admit the client or switch to a different simulation.
    writeFile(root / "scripts/server.v2.lua", "error('server startup rejected')");
    session.setStartingCell(config.mCell);
    session.newGame({});
    waitForEvent(session, Event::ConnectionFailed);
    if (session.isConnected() || session.isConnecting() || session.assignment() || session.isSinglePlayer())
        throw std::runtime_error("Failed SERVER startup left a playable world");
}
