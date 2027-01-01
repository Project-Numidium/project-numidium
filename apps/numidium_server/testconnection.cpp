#include <charconv>
#include <chrono>
#include <cmath>
#include <components/esm3/loadpgrd.hpp>
#include <components/misc/vector.hpp>
#include <fstream>
#include <iostream>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <thread>

#include <components/esm/attr.hpp>
#include <components/esm3/esmwriter.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/navigation/navigator.hpp>
#include <components/network/activationprotocol.hpp>
#include <components/network/actorprotocol.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/inventory.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/network/characterprotocol.hpp>
#include <components/network/client.hpp>
#include <components/network/interactionprotocol.hpp>
#include <components/network/movementtick.hpp>
#include <components/network/inventorysave.hpp>
#include <components/network/combatprotocol.hpp>
#include <components/network/content.hpp>
#include <components/network/protocol.hpp>
#include <components/network/server.hpp>
#include <components/network/session.hpp>
#include <components/network/sessionscripts.hpp>
#include <components/network/worldprotocol.hpp>
#include <components/persistence/database.hpp>
#include <components/persistence/store.hpp>
#include <components/physics/characterworld.hpp>
#include <components/sqlite3/db.hpp>

void verifyMultiplayerScripts(Network::Content::Config config);
void verifyPhysics();
void verifyPhysicsParity(bool trace);
void verifyTerrainParity(const char* config);
void verifyPhysicsInteractions();
void verifyStreaming(Network::Content::Config config);
void verifyCombatRules();
void verifyGameplayContacts(const char* config);
void verifyAnimationAttachments(const char* config);
void verifyInventory(const Network::Content::Config& config);
void verifyInterior(const Network::Content::Config& config);
void verifyDialogue(const Network::Content::Config& config);
void verifyTravel(const Network::Content::Config& config);

namespace
{
    using Clock = std::chrono::steady_clock;

    using Network::Client;

    bool admitted(Client& client)
    {
        client.poll();
        return client.connected();
    }

    bool closedWithReason(Client& client, std::string_view reason)
    {
        try
        {
            client.poll();
            return false;
        }
        catch (const Network::ConnectionClosed& e)
        {
            if (e.what() != reason)
                throw;
            return true;
        }
    }

    template <class Predicate>
    void waitFor(
        Network::Transport& transport, std::optional<Network::Server>& server, Predicate ready, const char* error)
    {
        const auto deadline = Clock::now() + std::chrono::seconds(4);
        do
        {
            transport.poll();
            if (server)
                server->poll();
            if (ready())
                return;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } while (Clock::now() < deadline);
        throw std::runtime_error(error);
    }

    void writePathgrid(ESM::ESMWriter& writer, std::string_view name, int x, int distance, bool deleted = false)
    {
        ESM::Pathgrid grid{};
        grid.mCell = ESM::RefId::stringRefId(name);
        grid.mData.mX = x;
        grid.mData.mPoints = 2;
        grid.mPoints = { { 0, 0, 0 }, { distance, 0, 0 } };
        grid.mEdges = { { 0, 1 }, { 1, 0 } };
        writer.startRecord(ESM::REC_PGRD);
        grid.save(writer, deleted);
        writer.endRecord(ESM::REC_PGRD);
    }

    void writeWorldFixture(const std::filesystem::path& content, std::string_view name)
    {
        std::ofstream output(content, std::ios::binary | std::ios::trunc);
        output.exceptions(std::ios::failbit | std::ios::badbit);
        ESM::ESMWriter writer;
        writer.setVersion();
        writer.setType(0);
        writer.setFormatVersion(ESM::DefaultFormatVersion);
        writer.setRecordCount(4);
        writer.save(output);

        ESM::Door base;
        base.blank();
        base.mId = ESM::RefId::stringRefId("network test door");
        base.mOpenSound = ESM::RefId::stringRefId("hinge open");
        base.mCloseSound = ESM::RefId::stringRefId("hinge close");
        writer.startRecord(ESM::REC_DOOR);
        base.save(writer);
        writer.endRecord(ESM::REC_DOOR);

        ESM::Cell cell;
        cell.blank();
        cell.mName = name;
        cell.mData.mFlags = ESM::Cell::Interior;
        writer.startRecord(ESM::REC_CELL);
        cell.save(writer);
        ESM::CellRef reference = ESM::makeBlankCellRef();
        reference.mRefID = base.mId;
        reference.mRefNum = { 7, 0 };
        reference.mTeleport = true;
        reference.save(writer);
        reference.mRefNum.mIndex = 9;
        reference.mTeleport = false;
        reference.save(writer);
        writer.endRecord(ESM::REC_CELL);
        writePathgrid(writer, name, 0, 100);
        writePathgrid(writer, "Ocean", 5, 100);
        writer.close();
    }

    void writePlugin(
        const std::filesystem::path& path, std::string_view author, const std::filesystem::path& master = {})
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.exceptions(std::ios::failbit | std::ios::badbit);
        ESM::ESMWriter writer;
        writer.setVersion();
        writer.setType(0);
        writer.setFormatVersion(ESM::DefaultFormatVersion);
        writer.setAuthor(author);
        writer.setRecordCount(master.empty() ? 0 : 6);
        if (!master.empty())
            writer.addMaster(master.filename().string(), std::filesystem::file_size(master));
        writer.save(output);
        if (!master.empty())
        {
            ESM::Cell cell;
            cell.mName = "Network Test Interior";
            cell.mData.mFlags = ESM::Cell::Interior;
            writer.startRecord(ESM::REC_CELL);
            cell.save(writer);
            ESM::CellRef reference = ESM::makeBlankCellRef();
            reference.mRefID = ESM::RefId::stringRefId("network test door");
            reference.mRefNum = { 9, 1 };
            reference.mIsLocked = true;
            reference.mLockLevel = 10;
            reference.save(writer);
            reference.mRefNum.mContentFile = 0;
            reference.mIsLocked = false;
            reference.mLockLevel = 0;
            reference.save(writer);
            writer.endRecord(ESM::REC_CELL);

            // Only the addon supplies this exterior cell and its portal to an unnamed ocean cell.
            ESM::Cell exterior;
            exterior.mData.mX = 0;
            exterior.mData.mY = 0;
            writer.startRecord(ESM::REC_CELL);
            exterior.save(writer);
            reference.mRefNum.mIndex = 11;
            reference.mTeleport = true;
            reference.mPos = { { 80, 4096, -2015 }, {} };
            reference.mDoorDest = { { 45056, 4096, -2000 }, {} };
            reference.save(writer);
            writer.endRecord(ESM::REC_CELL);
            writePathgrid(writer, cell.mName, 0, 200);
            writePathgrid(writer, "Ocean", 5, 100, true);
            writePathgrid(writer, "West", -1, 100);
            writePathgrid(writer, "Origin", 0, 300);
        }
        writer.close();
    }

    void writeConfig(const std::filesystem::path& path, std::string_view entries, bool overlay = false)
    {
        std::ofstream output(path);
        output.exceptions(std::ios::failbit | std::ios::badbit);
        output << "data=content-match-base\n";
        if (overlay)
            output << "data=content-match-overlay\n";
        output << "cell=Network Test Interior\nport=25567\n" << entries;
    }

    void verifyIdentityStorage(const Network::WorldSession& world)
    {
        using namespace Network;
        const std::filesystem::path profile = "network-test-profile";
        const std::filesystem::path corrupt = "network-test-invalid";
        std::filesystem::create_directories(profile);
        std::filesystem::create_directories(corrupt);
        const auto account = loadOrCreateAccountId(profile);
        if (account != loadOrCreateAccountId(profile) || AccountId::parse(account.toString()) != account
            || AccountId::parse("00000000-0000-0000-0000-000000000000") || AccountId::parse("invalid"))
            throw std::runtime_error("Account ID did not survive a profile reload or accepted invalid input");

        const auto path = corrupt / "multiplayer-account.id";
        std::ofstream(path) << "corrupt\n";
        bool rejected = false;
        try
        {
            loadOrCreateAccountId(corrupt);
        }
        catch (const std::runtime_error&)
        {
            rejected = true;
        }
        std::string original;
        std::ifstream(path) >> original;
        if (!rejected || original != "corrupt")
            throw std::runtime_error("An unreadable account was silently replaced");

        WorldSession fresh(world.fingerprint(), world.door().mId);
        const auto* player = fresh.createCharacter(account, "Player");
        if (!player || fresh.identity().mId == world.identity().mId)
            throw std::runtime_error("New worlds with identical content must have independent identities");
        const auto character = player->mCharacter;
        fresh.removePlayer(player->mActor.mId);
        const auto& identity = fresh.identity();
        if (!fresh.players().empty() || fresh.characters(account).front().mId != character
            || WorldId::parse(identity.mId.toString()) != identity.mId
            || CharacterId::parse(character.toString()) != character)
            throw std::runtime_error("Offline character identity was lost");

        WorldSession restored(world.fingerprint(), world.door().mId, identity);
        const auto* returning = restored.selectCharacter(account, character);
        if (restored.identity().mId != identity.mId || !returning || returning->mCharacter != character)
            throw std::runtime_error("Restoring world identities changed a character");

        const PlayerAssignment assignment{ identity.mId, character, returning->mActor.mId };
        auto packet = makePlayerAssignment(assignment);
        if (!readPlayerAssignment(packet) || readPlayerAssignment(std::span(packet).first(packet.size() - 1)))
            throw std::runtime_error("Invalid assignment packet size handling");
        packet[headerSize + 6] = 0;
        if (readPlayerAssignment(packet))
            throw std::runtime_error("Accepted invalid world ID");
    }

    void verifyCharacterLimits(Network::WorldSession world)
    {
        using namespace Network;
        const auto account = AccountId::generate();
        for (const auto* invalid : { "", " ", " Name", "Name ", "New\nLine", "\xc0\xaf", "\xed\xa0\x80", "\xff" })
            if (world.createCharacter(account, invalid))
                throw std::runtime_error("Accepted invalid character name");
        if (world.createCharacter(account, std::string(maxCharacterNameBytes + 1, 'a'))
            || !world.characters(account).empty())
            throw std::runtime_error("Invalid character creation changed the roster");

        for (std::size_t i = 0; i < maxCharacters; ++i)
        {
            const auto* player = world.createCharacter(account, std::to_string(i));
            if (!player || world.createCharacter(account, "Already playing"))
                throw std::runtime_error("Incorrect character creation while playing");
            world.removePlayer(player->mActor.mId);
        }
        if (world.createCharacter(account, "Overflow"))
            throw std::runtime_error("Character limit exceeded");

        auto packet = makeCharacterList(world.characters(account), "Bitter Coast");
        std::string title;
        if (!readCharacterList(packet, &title) || title != "Bitter Coast")
            throw std::runtime_error("Failed to read full character list");
        auto invalid = packet;
        invalid[headerSize + 1] = 0;
        if (readCharacterList(invalid))
            throw std::runtime_error("Accepted invalid world title");
        packet.pop_back();
        if (readCharacterList(packet))
            throw std::runtime_error("Accepted truncated character list");
    }

    void verifyPrivateMovement()
    {
        using namespace Network;
        auto scripts = std::make_shared<LuaV2::Bundle>();
        scripts->mSources.push_back({ LuaV2::ScriptKind::Server, "stop.v2.lua", R"(
            local services = Numidium.Services
            local ticks = 0
            services.RunService.Heartbeat:Connect(function()
                ticks += 1
                local actor = services.PlayerService:GetPlayers()[1].Actor
                actor:SetAttribute("Ticks", ticks, true)
                actor:SetAttribute("PlayerControlsDisabled", ticks < 4, true)
            end)
        )", "test" });

        Transport transport;
        const ContentFingerprint content{ 1 };
        Server server(transport, 0, WorldSession(content, 1, {}, scripts), {}, true);
        Client client(transport, 0, makeHello(content, AccountId::generate()), false, server.connectLocal());
        const auto deadline = Clock::now() + std::chrono::seconds(4);
        while (!admitted(client))
        {
            transport.poll();
            server.pollBeforeEntry();
            if (Clock::now() >= deadline)
                throw std::runtime_error("Private player admission timed out");
        }

        const auto replica = client.world()->find("actor:" + std::to_string(*client.actorId()));
        const auto start = replica->mState.mPosition;
        LuaV2::Movement input{ .mRight = 1, .mRun = true };
        const auto first = server.advanceLocal(movementSeconds / 2, input, 0, false);
        if (first.mPosition.mX <= start.mX || first.mSpeed <= 0)
            throw std::runtime_error("Private movement waited for a heartbeat");
        const auto stopped = server.advanceLocal(movementSeconds / 2, input, 0, false);
        input.mYaw = 1;
        const auto locked = server.advanceLocal(movementSeconds, input, 0, false);
        if (locked.mPosition != stopped.mPosition || locked.mSpeed != 0 || locked.mActor.mYaw != 1)
            throw std::runtime_error("Control lock failed to stop movement independently of looking");
        client.poll();
        if (replica->mState.mPosition != start)
            throw std::runtime_error("Private movement required an early network snapshot");
        const auto published = server.advanceLocal(movementSeconds, input, 0, false);
        client.poll();
        if (published.mPosition != stopped.mPosition || replica->mState.mPosition != stopped.mPosition
            || replica->mState.mAttributes.at("Ticks") != LuaV2::Value(3.))
            throw std::runtime_error("Expected three simulation ticks per snapshot");

        const auto paused = server.advanceLocal(1, input, 0, true);
        const auto resumed = server.advanceLocal(movementSeconds, input, 0, false);
        const auto unlocked = server.advanceLocal(movementSeconds, input, 0, false);
        if (paused.mActor != published.mActor || resumed.mPosition != stopped.mPosition
            || unlocked.mPosition == stopped.mPosition)
            throw std::runtime_error("Pause advanced physics or replayed held input");
    }

    void verifyExteriorReplication(Network::Content::Config config, bool embedded)
    {
        using namespace Network;
        config.mCell = "Esm3ExteriorCell:-1:0";
        config.mAdditionalCells.clear();
        const auto content = Content::loadWorld(config);
        auto scene = std::make_shared<EsmLoader::WorldContent>(*content.worldContent());
        // Keep the terrain collision, but choose a spawn just west of the boundary.
        scene->mLand.reset();
        scene->mWaterLevel.reset();
        scene->mEntry = ESM::Position{ { -72, 4096, -2000 }, {} };
        const auto west = "cell:" + config.mCell;
        const std::string east = "cell:Esm3ExteriorCell:0:0";
        scene->mInventory.mPlaced.push_back({ .mId = "100", .mKind = LuaV2::Kind::Container,
            .mParent = west, .mRecord = "record:crate", .mPosition = { -45, 4096, -2047 }, .mNetworkId = 100 });
        scene->mInventory.mPlaced.push_back({ .mId = "101", .mKind = LuaV2::Kind::Item,
            .mParent = west, .mRecord = "record:apple", .mPosition = { -55, 4096, -2047 }, .mNetworkId = 101,
            .mStack = LuaV2::ItemStack{} });

        Transport transport;
        std::optional<Server> server;
        auto scripts = std::make_shared<LuaV2::Bundle>();
        if (content.scripts())
            *scripts = *content.scripts();
        scripts->mSources.push_back({ LuaV2::ScriptKind::Server, "audience.v2.lua", R"(
            local services = Numidium.Services
            local replication = services.ReplicationService
            local event = replication:CreateEvent('Audience')
            local first
            services.PlayerService.PlayerAdded:Connect(function(player)
                if not first then
                    first = player
                    local crate = services.WorldService:GetObjectById('100')
                    replication:SetOwner(crate, player)
                    crate:SetAttribute('Secret', 'one', Numidium.Enum.ReplicationScope.Owner)
                end
            end)
            event.OnServerEvent:Connect(function(sender, hide)
                local crate = services.WorldService:GetObjectById('100')
                if sender == first then
                    replication:SetVisibleTo(crate, sender, not hide)
                    event:FireClient(sender, hide)
                    event:FireAllClients(crate)
                end
            end)
        )", "test" });
        server.emplace(transport, config.mPort,
            WorldSession(content.fingerprint(), DoorState{}, {}, scripts, {}, scene));
        std::optional<Client> traveller;
        const auto local = embedded
            ? server->connectLocal([&](std::uint32_t sequence) { traveller->travelStarting(sequence); })
            : 0;
        auto& client = traveller.emplace(transport, config.mPort, makeHello(content.fingerprint(), AccountId::generate()),
            false, local);
        waitFor(transport, server, [&] { return admitted(client); }, "Missing exterior snapshot");
        const auto graph = client.world();
        const auto actor = graph->find("actor:" + std::to_string(*client.actorId()));
        const auto crate = graph->find("100");
        const auto item = graph->find("101");
        const auto portal = graph->find(std::to_string(0x0100000b));
        if (!actor || actor->mState.mParent != west || !crate || !item || !portal || portal->mState.mParent != east)
            throw std::runtime_error("Missing local placements or neighboring activator");
        for (unsigned i = 1; i <= 9; ++i)
            client.send(makeMovement({ i, { .mRight = 1, .mRun = true } }));
        waitFor(transport, server, [&] {
            client.poll();
            return actor->mState.mParent == east;
        }, "Failed to cross the exterior seam");
        if (!crate->mValid || !item->mValid || !portal->mValid || !graph->mActiveCells.contains(west)
            || !graph->mActiveCells.contains(east) || graph->find("inventory:100"))
            throw std::runtime_error("Crossing replaced public objects or exposed a private inventory");

        Client other(transport, config.mPort, makeHello(content.fingerprint(), AccountId::generate()));
        waitFor(transport, server, [&] { return admitted(other); }, "Missing second exterior snapshot");
        const auto shared = other.world()->find("100");
        if (!shared || shared->mState.mAttributes.contains("Secret") || !crate->mState.mAttributes.contains("Secret"))
            throw std::runtime_error("Owner attribute leaked or missing");

        const auto inbox = graph->observe();
        const auto otherInbox = other.world()->observe();
        for (bool hide : { true, false })
        {
            graph->mReplication.mOutgoing.push_back({ "Audience", { hide }, {} });
            waitFor(transport, server, [&] {
                client.poll();
                other.poll();
                return inbox->mRemoteEvents.size() >= (hide ? 1 : 2) && !otherInbox->mRemoteEvents.empty();
            }, "Missing filtered remote event");
            if (static_cast<bool>(graph->find("100")) == hide || crate->mValid || !shared->mValid
                || graph->mSuppressedPlacements.contains(100) != hide || other.world()->mSuppressedPlacements.contains(100)
                || std::get<bool>(inbox->mRemoteEvents.front().mArguments.front()) != hide
                || otherInbox->mRemoteEvents.size() != 1 || inbox->mRemoteEvents.size() != (hide ? 1 : 2)
                || std::get<LuaV2::EventObject>(otherInbox->mRemoteEvents.front().mArguments.front()).mId != "100")
                throw std::runtime_error("Audience change or event reached the wrong client");
            inbox->mRemoteEvents.clear();
            otherInbox->mRemoteEvents.clear();
        }

        int starts = 0;
        inbox->mTravelStarting = [&](const LuaV2::ObjectPtr& door) {
            if (door != portal || !door->mValid || actor->mState.mParent != east || !client.travelPending()
                || !inbox->mActivations.empty())
                throw std::runtime_error("Travel feedback arrived after the source cell changed");
            ++starts;
        };
        otherInbox->mTravelStarting = [](const auto&) {
            throw std::runtime_error("Observer received the traveller's private cue");
        };
        const auto activatePortal = [&] {
            if (!client.requestActivation(portal->mState.mId) || !client.travelPending())
                throw std::runtime_error("Portal activation did not immediately suspend input");
            waitFor(transport, server, [&] {
                client.poll();
                return !client.travelPending();
            }, "Portal never released input");
            return client.takeActivationResult().value().mDecision;
        };

        ++portal->mState.mRevision; // Simulate a stale client receiving a rejection.
        if (activatePortal() != LuaV2::ActivationDecision::Reject || actor->mState.mParent != east || starts != 0)
            throw std::runtime_error("Stale portal changed cells");
        --portal->mState.mRevision;

        client.send(makeMovement({ 10, { .mForward = 1, .mYaw = 1, .mPitch = .7f } }));
        if (activatePortal() != LuaV2::ActivationDecision::Standard || actor->mState.mParent != "cell:Esm3ExteriorCell:5:0"
            || !graph->mActiveCells.contains(actor->mState.mParent) || actor->mState.mTravelSequence != 1
            || actor->mState.mRotation.mX != 0 || actor->mState.mRotation.mZ != 0)
            throw std::runtime_error("Portal released input before the destination was ready");
        other.poll();
        if (starts != 1 || inbox->mActivations.size() != 1)
            throw std::runtime_error("Expected one early cue and one confirmed travel event");
    }

    void verifyCharacterSelection(const Network::Content::Config& config)
    {
        using namespace Network;
        const auto content = Content::loadWorld(config);
        const auto hello = makeHello(content.fingerprint(), AccountId::generate());
        WorldSave save{ "network-test-characters", config };
        Transport transport;
        std::optional<Server> server;
        server.emplace(transport, config.mPort, content, save);
        save.mConfig.mWorldId = server->worldId();

        const auto waitForChoice = [&](Client& client) {
            waitFor(
                transport, server,
                [&] {
                    client.poll();
                    if (client.connected() || client.assignment() || client.door() || !client.actors().empty())
                        throw std::runtime_error("Received world state before character selection");
                    return client.choosingCharacter();
                },
                "Missing character list or selection retry");
        };
        const auto waitForSpawn = [&](Client& client, int expectedX) {
            waitFor(
                transport, server, [&] { return admitted(client) && client.actors().contains(*client.actorId()); },
                "Missing character assignment or actor snapshot");
            const auto& actor = client.actors().at(*client.actorId());
            if (actor.mX != expectedX || actor.mY != 0 || actor.mMovementSequence != 0)
                throw std::runtime_error("Incorrect restored character position or input sequence");
            return client.assignment()->mCharacter;
        };

        Client first(transport, config.mPort, hello, true);
        waitForChoice(first);
        if (!first.characters().empty())
            throw std::runtime_error("New account received an unexpected character");
        Client duplicate(transport, config.mPort, hello);
        waitFor(
            transport, server, [&] { return closedWithReason(duplicate, "Account already connected"); },
            "Second client claimed an account during character selection");
        first.createCharacter("Fara");
        const auto fara = waitForSpawn(first, 0);
        first.send(makeMovement({ 7, { 0, 1, true } }));
        waitFor(
            transport, server,
            [&] {
                first.poll();
                return first.actors().at(*first.actorId()).mX == 10;
            },
            "Character never moved");

        // Turning in place and changing the camera must survive a restart without another step forward.
        first.send(makeMovement({ 8, { .mYaw = 2.25f, .mPitch = -.25f, .mThirdPerson = true } }));
        waitFor(
            transport, server,
            [&] {
                first.poll();
                return first.actors().at(*first.actorId()).mMovementSequence == 8;
            },
            "Character never turned");

        Client other(transport, config.mPort, makeHello(content.fingerprint(), AccountId::generate()), true);
        waitForChoice(other);
        if (!other.characters().empty())
            throw std::runtime_error("Another account's character was disclosed");
        other.selectCharacter(fara);
        waitForChoice(other);
        other.selectCharacter(CharacterId::generate());
        waitForChoice(other);
        other.createCharacter("Fara");
        if (waitForSpawn(other, 0) == fara)
            throw std::runtime_error("Two accounts share a character");

        server.reset();
        server.emplace(transport, config.mPort, content, save);
        Client second(transport, config.mPort, hello, true);
        waitForChoice(second);
        if (second.characters().size() != 1 || second.characters().front().mId != fara)
            throw std::runtime_error("Private character list did not survive restart");
        second.createCharacter("Fara");
        waitForChoice(second);
        second.createCharacter("Borin");
        const auto borin = waitForSpawn(second, 0);
        if (borin == fara)
            throw std::runtime_error("Character creation reused an ID");

        server.reset();
        server.emplace(transport, config.mPort, content, save);
        Client returning(transport, config.mPort, hello, true);
        waitForChoice(returning);
        const auto list = returning.characters();
        if (list.size() != 2 || list[0].mId != borin || list[0].mName != "Borin" || list[1].mId != fara
            || list[1].mName != "Fara")
            throw std::runtime_error("Saved roster or default character is incorrect");
        returning.selectCharacter(fara);
        if (waitForSpawn(returning, 10) != fara)
            throw std::runtime_error("Selected the wrong character");
        const auto& facing = returning.actors().at(*returning.actorId());
        const auto actor = returning.world()->find("actor:" + std::to_string(facing.mId));
        if (facing.mYaw != 2.25f || facing.mPitch != -.25f || !actor->mState.mAttributes.contains("InitialThirdPerson"))
            throw std::runtime_error("Returning character lost facing or third-person view");

        server.reset();
        server.emplace(transport, config.mPort, content, save);
        Client automatic(transport, config.mPort, hello);
        if (waitForSpawn(automatic, 10) != fara)
            throw std::runtime_error("Automatic admission did not resume the last character");

        // Version 5 stored the cell and coordinates without any camera or facing data.
        server.reset();
        const auto directory = save.mUserData / "multiplayer" / "worlds" / save.mConfig.mWorldId->toString();
        Sqlite3::makeDb((directory / "world.sqlite3").string(), R"(
            ALTER TABLE characters DROP COLUMN yaw;
            ALTER TABLE characters DROP COLUMN pitch;
            ALTER TABLE characters DROP COLUMN third_person;
            UPDATE world SET version = 5;
        )");
        server.emplace(transport, config.mPort, content, save);
        Client migrated(transport, config.mPort, hello);
        if (waitForSpawn(migrated, 10) != fara)
            throw std::runtime_error("Lost selected character migrating a version 5 world");
        const auto& legacy = migrated.actors().at(*migrated.actorId());
        if (legacy.mYaw != 0 || legacy.mPitch != 0
            || migrated.world()->find("actor:" + std::to_string(legacy.mId))->mState.mAttributes.contains("InitialThirdPerson"))
            throw std::runtime_error("Incorrect camera defaults for a version 5 world");
        std::cout << "Verified private character lists, selection, rejection, and persistent positions.\n";
    }

    void verifyCharacterMigration(const Network::WorldSave& save, Network::AccountId account,
        const Network::PlayerAssignment& assignment, Network::DoorState door)
    {
        using namespace Network;
        const auto directory = save.mUserData / "multiplayer" / "worlds" / assignment.mWorld.toString();
        // Recreate format 1 from this test's single-character dedicated world.
        Sqlite3::makeDb((directory / "world.sqlite3").string(), R"(
            DROP TABLE records;
            DROP TABLE namespaces;
            ALTER TABLE characters RENAME TO current;
            CREATE TABLE characters (account TEXT PRIMARY KEY NOT NULL, character TEXT UNIQUE NOT NULL);
            INSERT INTO characters SELECT account, character FROM current;
            DROP TABLE current;
            UPDATE world SET version = 1;
        )");

        auto world = Content::loadWorld(save.mConfig);
        {
            WorldStore store(save, world);
            const auto& roster = world.characters(account);
            if (roster.size() != 1 || roster.front().mId != assignment.mCharacter
                || roster.front().mName != defaultCharacterName || world.door() != door)
                throw std::runtime_error("Format 1 migration lost world or character data");
            if (!world.createCharacter(account, "New character"))
                throw std::runtime_error("Could not add a character after migration");
            store.saveRoster(world, account);
        }

        auto resumed = Content::loadWorld(save.mConfig);
        WorldStore store(save, resumed);
        const auto& roster = resumed.characters(account);
        if (roster.size() != 2 || roster.front().mName != "New character" || roster.back().mId != assignment.mCharacter)
            throw std::runtime_error("Migrated roster did not survive another restart");
    }

    void verifyScopedDataMigration(const Network::WorldSave& save, const Network::PlayerAssignment& assignment)
    {
        using namespace Persistence;
        const auto directory = save.mUserData / "multiplayer" / "worlds" / assignment.mWorld.toString();
        const auto path = directory / "world.sqlite3";
        const Schema game{ { Domain::Game, "test.game" }, 1 };
        const Key key{ Scope::CharacterWorld, assignment.mCharacter.toString(), "visited" };
        const Value value{ Value::Array{ Value{ true }, Value{ false } } };

        // Format 2 already has multi-character rosters, but no scoped records.
        Sqlite3::makeDb(path.string(), "DROP TABLE records; DROP TABLE namespaces; UPDATE world SET version = 2;");
        auto world = Network::Content::loadWorld(save.mConfig);
        {
            Network::WorldStore store(save, world);
            auto data = store.data();
            data.registerNamespace(game);
            data.write(game, key, value);
        }
        {
            Network::WorldStore store(save, world);
            if (store.data().read(game, key) != value)
                throw std::runtime_error("World restart lost scoped data");
        }

        // Corrupt a value in this disposable world. Resume must leave its good backup untouched.
        Sqlite3::makeDb(path.string(), "UPDATE records SET value = X'FF';");
        try
        {
            Network::WorldStore store(save, world);
        }
        catch (const std::runtime_error&)
        {
            auto previous = openDatabase(directory / "previous.sqlite3");
            if (Store(*previous).read(game, key) != value)
                throw std::runtime_error("Failed resume replaced the last valid backup");
            return;
        }
        throw std::runtime_error("World with malformed scoped records was admitted");
    }

    Network::PlayerAssignment verifyWorldPersistence(const Network::Content::Config& config)
    {
        using namespace Network;
        const std::filesystem::path dedicated = "network-test-dedicated";
        const std::filesystem::path embedded = "network-test-profile";
        const auto content = Content::loadWorld(config);
        const auto id = content.identity().mId;
        const auto relative = std::filesystem::path("multiplayer") / "worlds" / id.toString();
        WorldSave resume{ dedicated, config };
        resume.mConfig.mWorldId = id;

        Transport transport;
        std::optional<Server> server;
        server.emplace(transport, config.mPort, content, WorldSave{ dedicated, config });
        server.reset(); // No client has ever joined this world.

        const auto expectFailure = [](const WorldSave& save, WorldSession world) {
            try
            {
                WorldStore store(save, world);
            }
            catch (const std::exception&)
            {
                return;
            }
            throw std::runtime_error("Opened an incompatible, unavailable or busy world");
        };
        auto invalid = resume;
        invalid.mConfig.mWorldId = WorldId::generate();
        expectFailure(invalid, content);
        invalid = resume;
        invalid.mConfig.mCell = "Wrong interior";
        expectFailure(invalid, content);
        // A host may change its load order on restart. Joining peers still have to match
        // the running session (verified independently in verifyRejected).
        const ContentMapping mapping({ "world.esm", "patch.esp", "extra.esp" },
            { "world.esm", "new.esp", "other.esp", "patch.esp" });
        if (mapping.reference(0x01000007) != 0x03000007 || mapping.reference(0x02000007)
            || mapping.reference(0xff000007) != 0xff000007 || mapping.object("inventory:16777223") != "inventory:50331655"
            || mapping.object("equipment:33554439") || mapping.object("stack:123") != "stack:123"
            || !mapping.added(0x01000007) || mapping.added(0x03000007))
            throw std::runtime_error("Incorrect saved reference mapping");

        for (const auto file : { "server-changed.cfg", "server-reordered.cfg", "server-reduced.cfg", "server-content.cfg" })
        {
            auto changed = Content::readConfig(file);
            changed.mWorldId = id;
            server.emplace(transport, changed.mPort, Content::loadWorld(changed), WorldSave{ dedicated, changed });
            std::vector<std::string> expected;
            for (const auto& path : changed.mContent)
                expected.push_back(Content::logicalName(path));
            if (server->worldId() != id || savedContentFiles(server->store().database()) != expected)
                throw std::runtime_error("Failed to migrate the world manifest");
            server.reset();
        }

        const auto beforeStart = std::chrono::steady_clock::now();
        server.emplace(transport, config.mPort, Content::loadWorld(config), resume);
        expectFailure(resume, content);
        const auto account = loadOrCreateAccountId(embedded);
        Client client(transport, config.mPort, makeHello(content.fingerprint(), account));
        waitFor(
            transport, server, [&] { return admitted(client) && client.door().has_value(); },
            "Could not join a world restored with zero players");
        const auto assignment = client.assignment();
        if (!assignment || assignment->mWorld != id || client.door() != content.door())
            throw std::runtime_error("Restored a different world");

        const DoorState opened{ content.door().mId, 1, true };
        client.send(makeActivation({ opened.mId, 0, 1 }));
        waitFor(
            transport, server,
            [&] {
                client.poll();
                return client.door() == opened;
            },
            "Door did not open in the resumed world");
        const auto now = std::chrono::steady_clock::now();
        if (!readCharacters(server->store().database(), account).empty()
            || server->saveIfDue(beforeStart + std::chrono::seconds(299))
            || !server->saveIfDue(now + std::chrono::minutes(5))
            || server->saveIfDue(now + std::chrono::minutes(5)))
            throw std::runtime_error("Incorrect multiplayer save interval");

        client.send(makeActivation({ opened.mId, opened.mRevision, 2 }));
        waitFor(transport, server, [&] {
            client.poll();
            return !client.door()->mOpen;
        }, "Door did not close before quitting");
        // Quitting must save the character without replacing the checkpoint's open door.
        server.reset();

        if (!std::filesystem::is_regular_file(dedicated / relative / "previous.sqlite3"))
            throw std::runtime_error("Missing backup of the previous world");
        std::filesystem::create_directories((embedded / relative).parent_path());
        std::filesystem::copy(dedicated / relative, embedded / relative, std::filesystem::copy_options::recursive);
        auto restored = Content::loadWorld(config);
        WorldStore store({ embedded, resume.mConfig }, restored);
        if (restored.characters(account).front().mId != assignment->mCharacter || !restored.players().empty()
            || restored.door() != opened)
            throw std::runtime_error("World transfer lost persistent state or restored live actors");
        verifyCharacterMigration(resume, account, *assignment, opened);
        verifyScopedDataMigration(resume, *assignment);
        return *assignment;
    }

    void verifyRemoteAccess(Network::Content::Config config)
    {
        using namespace Network;
        Transport transport;
        auto world = Content::loadWorld(config);
        const auto worldId = world.identity().mId;
        const auto fingerprint = world.fingerprint();
        const auto hello = makeHello(fingerprint, AccountId::generate());
        WorldSave save{ "network-test-remote", config };
        std::optional<Server> server;
        server.emplace(transport, config.mPort, std::move(world), save, false, "0.0.0.0");
        const auto invite = server->inviteCode().value();
        Destination endpoint{ "127.0.0.1", invite, "network-test-guest" };
        const auto rejected = [&](Destination destination, Hello request, std::string_view reason) {
            Client guest(transport, config.mPort, request, true, 0, std::move(destination));
            waitFor(transport, server, [&] {
                if (guest.choosingCharacter() || guest.connected())
                    throw std::runtime_error("Server disclosed a roster before authentication");
                return closedWithReason(guest, reason);
            }, "Remote login was not rejected");
        };

        rejected({}, hello, "TLS authentication failed");
        auto invalid = endpoint;
        invalid.mInvite.front() = invite.front() == '0' ? '1' : '0';
        rejected(invalid, hello, "TLS authentication failed. Check the server invite code.");
        invalid = endpoint;
        invalid.mInvite.back() = invite.back() == '0' ? '1' : '0';
        rejected(invalid, hello, "Invalid server invite");
        auto wrongContent = hello;
        wrongContent[headerSize] ^= 1;
        rejected(endpoint, wrongContent, "World content does not match the server");

        Client guest(transport, config.mPort, hello, false, 0, endpoint);
        waitFor(transport, server, [&] { return admitted(guest); }, "Authenticated guest could not join");
        if (guest.worldName().empty())
            throw std::runtime_error("Guest did not receive world name");
        const auto character = guest.assignment()->mCharacter;
        rejected(endpoint, makeHello(fingerprint, AccountId::generate()), "Account already connected");

        // Same invite and local UUID, different key. No access to the first player's character.
        auto other = endpoint;
        other.mProfile = "network-test-second-guest";
        Client second(transport, config.mPort, hello, true, 0, other);
        waitFor(transport, server, [&] {
            second.poll();
            return second.choosingCharacter();
        }, "Second guest could not select a character");
        if (!second.characters().empty())
            throw std::runtime_error("Remote accounts shared a roster");
        second.createCharacter("Guest");
        waitFor(transport, server, [&] { return admitted(second); }, "Second guest could not enter the world");
        const auto door = guest.door().value();
        guest.send(makeActivation({ door.mId, door.mRevision, 1 }));
        waitFor(transport, server, [&] {
            guest.poll();
            second.poll();
            return guest.door()->mOpen && second.door() == guest.door();
        }, "Encrypted gameplay did not replicate");

        server->saveIfDue(std::chrono::steady_clock::now() + multiplayerSaveInterval);
        const auto secondId = second.assignment()->mCharacter;
        server.reset();
        save.mConfig.mWorldId = worldId;
        server.emplace(transport, config.mPort, Content::loadWorld(config), save, false, "0.0.0.0");
        rejected(endpoint, hello, "TLS authentication failed. Check the server invite code.");
        endpoint.mInvite = server->inviteCode().value();
        Client returning(transport, config.mPort, hello, false, 0, endpoint);
        waitFor(transport, server, [&] { return admitted(returning); }, "Guest could not resume");
        if (returning.assignment()->mCharacter != character || !returning.door()->mOpen)
            throw std::runtime_error("Remote character or world lost on restart");
        other.mInvite = endpoint.mInvite;
        Client visitor(transport, config.mPort, hello, true, 0, other);
        waitFor(transport, server, [&] {
            visitor.poll();
            return visitor.choosingCharacter();
        }, "Missing guest character options");
        if (visitor.characters().size() != 1 || visitor.characters().front().mId != secondId)
            throw std::runtime_error("Unexpected character on the guest roster");
        visitor.selectCharacter(character);
        waitFor(transport, server, [&] {
            visitor.poll();
            return visitor.choosingCharacter();
        }, "Guest could select another account's character");
        visitor.selectCharacter(secondId);
        waitFor(transport, server, [&] { return admitted(visitor); }, "Guest could not resume its own character");
        if (visitor.assignment()->mCharacter != secondId || !visitor.door()->mOpen)
            throw std::runtime_error("Joining changed the multiplayer world");
        std::cout << "Verified TLS, invite rotation, world rosters and restart.\n";
    }

    void verifyWorldCopy(Network::Content::Config config)
    {
        using namespace Network;
        const std::filesystem::path root = "network-test-copy";
        const auto account = AccountId::generate();
        auto original = Content::loadWorld(config);
        const auto id = original.identity().mId;
        const auto source = root / "multiplayer" / "worlds" / id.toString();
        config.mWorldName = "Original";
        auto player = original.createCharacter(account, "Velyn");
        const auto character = player->mCharacter;
        original.removePlayer(player->mActor.mId);
        {
            WorldStore saved({ root, config }, original);
            std::ofstream(source / "singleplayer") << config.mCell;
        }
        const auto read = [&] {
            std::ifstream file(source / "world.sqlite3", std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(file), {});
        };
        const auto before = read();
        config.mWorldId = id;
        try
        {
            WorldStore forbidden({ root, config }, original);
            throw std::runtime_error("Hosted the original private world in place");
        }
        catch (const std::invalid_argument&)
        {
        }
        config.mCopyPrivate = true;
        config.mWorldName = "Online";
        auto clone = Content::loadWorld(config);
        {
            WorldStore copied({ root, config }, clone);
            if (clone.identity().mId == id || copied.name() != "Online" || clone.characters(account).size() != 1
                || clone.characters(account).front().mId != character)
                throw std::runtime_error("World copy lost its identity, title or character");
        }
        const auto catalogue = listWorlds(root, config.mContent);
        const auto found = std::ranges::find(catalogue, id, &WorldSummary::mId);
        const auto copy = std::ranges::find(catalogue, clone.identity().mId, &WorldSummary::mId);
        if (found == catalogue.end() || !found->mPrivate || found->mName != "Original" || before != read()
            || copy == catalogue.end() || copy->mPrivate || !copy->mStatus.empty() || copy->mName != "Online")
            throw std::runtime_error("Invalid world catalogue or original world changed");
        std::cout << "Verified world catalogue, copy identity and byte-equivalent private save.\n";
    }

    void verifyEmbeddedSession(const Network::Content::Config& config, const Network::PlayerAssignment& saved)
    {
        using Type = Network::Session::Event::Type;
        if (!Network::validAddress("localhost", false) || !Network::validAddress("::1", false)
            || !Network::validAddress("0.0.0.0", true) || Network::validAddress("0.0.0.0", false)
            || Network::validAddress("127.0.0.1:25565", false))
            throw std::runtime_error("Invalid endpoint validation");

        Network::Session session(config.mContent, "network-test-profile");
        const auto expect = [&](Type type) {
            const auto deadline = Clock::now() + std::chrono::seconds(4);
            while (Clock::now() < deadline)
            {
                if (const auto event = session.poll())
                {
                    if (event->mType != type || (type != Type::Connected && event->mReason.empty()))
                        throw std::runtime_error("Unexpected network event: " + event->mReason);
                    if (session.isConnecting() || session.assignment().has_value() != (type == Type::Connected)
                        || session.isConnected() != (type == Type::Connected)
                        || session.isHosting() != (type == Type::Connected))
                        throw std::runtime_error("Session state disagrees with the network event");
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            throw std::runtime_error("Timed out waiting for embedded session");
        };

        try
        {
            session.newGame({});
            throw std::logic_error("Started a game without a configured starting cell");
        }
        catch (const std::runtime_error& error)
        {
            if (std::string_view(error.what()).find("starting cell") == std::string_view::npos
                || session.isConnecting() || session.isSinglePlayer())
                throw;
        }

        session.newGame(config.mCell, true);
        expect(Type::Connected);
        if (!session.isSinglePlayer() || !session.enteringWorld())
            throw std::runtime_error("Explicit start did not enter an embedded world");
        session.disconnect();
        expect(Type::Disconnected);

        session.setStartingCell(config.mCell);
        session.newGame({}, false, "Bitter Coast");
        expect(Type::Connected);
        session.enterWorld();
        const auto initial = session.advanceLocal(1.0 / 144, { .mRight = 1, .mRun = true });
        if (!initial.mActor.mMovementSequence || session.poll(1.0 / 144))
            throw std::runtime_error("Private session did not return an authoritative frame");
        const auto next = session.advanceLocal(1.0 / 144, {});
        if (next.mActor.mMovementSequence != initial.mActor.mMovementSequence + 1 || session.poll(1.0 / 144))
            throw std::runtime_error("Private session stepped twice during polling");
        const auto firstPlayer = session.assignment().value();
        const auto worldId = firstPlayer.mWorld;
        const auto profileId = firstPlayer.mCharacter;
        if (std::filesystem::exists(session.privateDirectory(worldId)))
            throw std::runtime_error("Private movement created a save");
        if (session.worldName() != "Bitter Coast")
            throw std::runtime_error("Private world name lost during creation");
        const auto checkView = [&](float yaw, float pitch, bool thirdPerson) {
            const auto id = session.assignment()->mActor;
            const auto& client = session.connectedClient();
            const auto& pose = client.actors().at(id);
            const auto actor = client.world()->find("actor:" + std::to_string(id));
            const auto& attributes = actor->mState.mAttributes;
            const bool third = attributes.contains("InitialThirdPerson")
                && attributes.at("InitialThirdPerson") == LuaV2::Value(true);
            if (pose.mYaw != yaw || pose.mPitch != pitch || third != thirdPerson)
                throw std::runtime_error("Snapshot lost player facing or camera mode");
        };
        session.advanceLocal(1.0 / 60, { .mYaw = 1.125f, .mPitch = -0.375f, .mThirdPerson = true });
        session.poll(1.0 / 60);
        const std::vector<char> preview{ 'j', 'p', 'g' };
        const auto slot = session.saveSnapshot("Arrival", "Manual", {}, preview, 1);
        if (session.screenshot({ worldId, profileId, slot }) != preview)
            throw std::runtime_error("Lost snapshot preview");
        session.saveSnapshot("Revised", "Manual", slot, preview, 1);
        session.advanceLocal(1.0 / 60, { .mYaw = -2.f, .mPitch = .5f });
        session.poll(1.0 / 60);
        session.saveSnapshot("Quick 1", "Quick", {}, {}, 1);
        session.saveSnapshot("Quick 2", "Quick", {}, {}, 1);
        session.saveSnapshot("Automatic", "Auto", {}, {}, 1);
        const auto entries = Network::snapshots(
            session.privateDirectory(worldId), worldId, session.account(), profileId, session.gameId());
        if (entries.size() != 3 || std::ranges::none_of(entries, [](const auto& s) { return s.mDescription == "Revised"; })
            || std::ranges::none_of(entries, [](const auto& s) { return s.mDescription == "Quick 2"; }))
            throw std::runtime_error("Snapshot rotation or overwrite failed");
        session.disconnect();
        expect(Type::Disconnected);
        // Only the current save has finished naming the character. Loading the earlier slot must
        // restore its own character data without editing the latest save.
        {
            auto db = Persistence::openDatabase(session.privateDirectory(worldId) / "world.sqlite3");
            Persistence::Store data(*db);
            const Persistence::Schema simulation{ { Persistence::Domain::Game, "simulation" }, 1 };
            const Persistence::Key key{ Persistence::Scope::Character, profileId.toString(), "mechanics" };
            auto mechanics = data.read(simulation, key).value();
            auto& groups = std::get<Persistence::Value::Map>(mechanics.mData);
            groups["MWProfile"] = Persistence::Value{ Persistence::Value::Map{
                { "Name", Persistence::Value{ std::string("Velyn") } } } };
            data.write(simulation, key, mechanics);
        }
        session.play({ worldId, profileId, slot });
        expect(Type::Connected);
        checkView(1.125f, -0.375f, true);
        if (session.worldName() != "Bitter Coast" || session.assignment()->mCharacter != profileId
            || session.profiles(worldId).size() != 1 || session.profiles(worldId).front().mName == "Velyn"
            || session.screenshot({ worldId, profileId, {} }) != preview)
            throw std::runtime_error("Private snapshot did not restore the world and its character");
        session.disconnect();
        expect(Type::Disconnected);
        session.play({ worldId, profileId, {} });
        expect(Type::Connected);
        checkView(-2.f, .5f, false);
        if (!session.screenshot({ worldId, profileId, {} }).empty() || session.profiles(worldId).at(0).mName != "Velyn")
            throw std::runtime_error("Loading without saving overwrote the latest private checkpoint");
        session.disconnect();
        expect(Type::Disconnected);

        session.singlePlayer(config.mCell, {}, {}, "Second world");
        expect(Type::Connected);
        const auto other = session.assignment().value();
        session.saveSnapshot("Another world", "Manual", {}, {}, 1);
        session.disconnect();
        expect(Type::Disconnected);
        if (other.mCharacter == profileId || session.profiles(worldId).size() != 1
            || session.profiles(other.mWorld).size() != 1 || session.profiles(other.mWorld).front().mId != other.mCharacter)
            throw std::runtime_error("Single-player worlds shared a character");
        session.play({ other.mWorld, profileId, {} });
        expect(Type::ConnectionFailed);
        session.play({ worldId, other.mCharacter, slot });
        expect(Type::ConnectionFailed);
        session.play({ other.mWorld, other.mCharacter, slot });
        expect(Type::ConnectionFailed);
        session.host(config.mPort, config.mCell, worldId, false, {}, "127.0.0.1", "Online copy", true);
        expect(Type::Connected);
        const auto copy = session.assignment().value();
        if (copy.mWorld == worldId || copy.mCharacter != profileId || session.worldName() != "Online copy"
            || std::filesystem::exists(session.userData() / "multiplayer" / "worlds" / copy.mWorld.toString() / "snapshots"))
            throw std::runtime_error("Hosting did not create a separate world with one current character");
        session.saveAndDisconnect();
        expect(Type::Disconnected);
        {
            const auto db = Network::readSave(
                session.userData() / "multiplayer" / "worlds" / copy.mWorld.toString() / "world.sqlite3");
            if (Network::readCharacters(*db, session.account()).at(0).mName != "Velyn")
                throw std::runtime_error("Hosted copy lost the saved character name");
        }
        if (!session.deleteSnapshot({ worldId, profileId, slot }))
            throw std::runtime_error("Could not delete a private snapshot after hosting the copy");

        session.host(config.mPort, config.mCell, Network::WorldId::generate());
        expect(Type::ConnectionFailed);
        session.host(config.mPort, config.mCell, saved.mWorld);
        expect(Type::Connected);
        if (session.assignment()->mWorld != saved.mWorld || session.assignment()->mCharacter != saved.mCharacter)
            throw std::runtime_error("Embedded host did not restore the dedicated world's character");
        session.disconnect();
        expect(Type::Disconnected);

        session.host(config.mPort, "Missing cell");
        expect(Type::ConnectionFailed);
        session.host(config.mPort, config.mCell);
        if (!session.isConnecting() || session.poll())
            throw std::runtime_error("Expected pending world preparation");
        session.disconnect();
        expect(Type::Disconnected);

        // A cancelled scan must never create a listener, and a stopped host must release the port.
        for (int i = 0; i < 2; ++i)
        {
            session.host(config.mPort, config.mCell);
            expect(Type::Connected);
            session.disconnect();
            expect(Type::Disconnected);
            if (session.poll())
                throw std::runtime_error("Duplicate disconnect event");
        }
        session.host(config.mPort, config.mCell, saved.mWorld, false, {}, "0.0.0.0");
        expect(Type::Connected);
        if (!session.inviteCode() || session.assignment()->mCharacter != saved.mCharacter)
            throw std::runtime_error("Remote host lost its local character or invite code");
        session.saveAndDisconnect();
        expect(Type::Disconnected);
        if (session.inviteCode())
            throw std::runtime_error("Stopped host kept its invite");
        std::cout << "Verified embedded hosting, cancellation, failure, and reconnect.\n";
    }

    void verifyRejected(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Network::ContentFingerprint fingerprint)
    {
        Client client(transport, port, Network::makeHello(fingerprint, Network::AccountId::generate()));
        waitFor(
            transport, server, [&] { return closedWithReason(client, "World content does not match the server"); },
            "Expected a content mismatch rejection");
    }

    void verifyObjectMessages()
    {
        using namespace Network;
        LuaV2::ObjectState state{ .mId = "example",
            .mKind = LuaV2::Kind::Item,
            .mParent = "container",
            .mPosition = { 1.25f, 2, -3 },
            .mAttributes = { { "active", true }, { "cost", 2.5 }, { "name", std::string("item") } } };
        state.mStack = LuaV2::ItemStack{.mCount=3,.mWeight=1.25f,.mLegacy = { .mCondition=45,.mCharge=23.f,.mSoul="rat" } };
        LuaV2::World baseline(false);
        baseline.apply(state, false);
        auto next = state;
        next.mPosition.mX += 5;
        next.mAttributes.erase("name");
        next.mAttributes["active"] = false;
        next.mAttributes["ItemProperty:Test.Quality"] = 42.;
        const auto delta = makeObjectDelta(state, next, {});
        const auto changed = readObjectUpdate(delta, &baseline);
        if (!changed || changed->mState != next || readObjectUpdate(delta) || !makeObjectDelta(next, next, {}).empty())
            throw std::runtime_error("Invalid object delta or baseline");
        for (std::size_t i = 0; i < delta.size(); ++i)
            if (readObjectUpdate(std::span(delta).first(i), &baseline))
                throw std::runtime_error("Accepted truncated object delta");

        const auto packet = makeRemoteEvent({ "test", { true, 3.5, std::string("hi"), LuaV2::EventObject{ "npc" } }, "forged" });
        const auto event = readRemoteEvent(packet);
        if (!event || event->mName != "test" || !event->mPlayer.empty() || event->mArguments.size() != 4
            || !std::get<bool>(event->mArguments[0]) || std::get<double>(event->mArguments[1]) != 3.5
            || std::get<std::string>(event->mArguments[2]) != "hi"
            || std::get<LuaV2::EventObject>(event->mArguments[3]).mId != "npc")
            throw std::runtime_error("Remote event routing or argument mismatch");
        for (std::size_t i = 0; i < packet.size(); ++i)
            if (readRemoteEvent(std::span(packet).first(i)))
                throw std::runtime_error("Accepted truncated remote event");

        state.mViewerData["FactionRanks"]["guild"] = 2.;
        state.mViewerData["Expelled"]["outcast"] = true;
        auto bytes = makeObjectUpdate(state, false, {});
        const auto update = readObjectUpdate(bytes);
        if (!update || update->mRemoved || update->mState != state)
            throw std::runtime_error("Object update round trip failed");
        for (std::size_t i = 0; i < bytes.size(); ++i)
            if (readObjectUpdate(std::span(bytes).first(i)))
                throw std::runtime_error("Accepted truncated object update");
        bytes.push_back(1);
        if (readObjectUpdate(bytes))
            throw std::runtime_error("Accepted trailing data in object update");

        LuaV2::ObjectState npc{ .mId = "npc", .mKind = LuaV2::Kind::NPC, .mBounds = { 29.28f, 133 } };
        const auto replica = readObjectUpdate(makeObjectUpdate(npc, false, {}));
        if (!replica || replica->mState != npc)
            throw std::runtime_error("NPC collision bounds lost during replication");
        npc.mBounds.mRadius = -1;
        if (readObjectUpdate(makeObjectUpdate(npc, false, {})))
            throw std::runtime_error("Accepted invalid actor radius");

        LuaV2::ObjectState body{ .mId = "actor:1", .mKind = LuaV2::Kind::Actor, .mBounds = { 29.28f, 133, 28.48f } };
        for (const auto* viewer : { "mine", "other" })
        {
            const auto updateBody = readObjectUpdate(makeObjectUpdate(body, false, viewer));
            if (!updateBody || updateBody->mState.mBounds != body.mBounds)
                throw std::runtime_error("Player collision bounds lost during replication");
        }

        LuaV2::ObjectState listener{ .mId = "player:1", .mKind = LuaV2::Kind::Player, .mCharacter = "mine" };
        listener.mInteraction = LuaV2::Interaction{ "mwscript:Name", 2, "Name", { "OK" } };
        listener.mInteraction->mItems["stack:1"] = { {}, 3 };
        listener.mInteraction->mItems["stack:2"] = { {}, -2 };
        listener.mSpeech = LuaV2::Speech{ 1, "npc", "line.wav", "Listen" };
        const auto own = readObjectUpdate(makeObjectUpdate(listener, false, "mine"));
        const auto other = readObjectUpdate(makeObjectUpdate(listener, false, "other"));
        if (!own || !other || own->mState.mInteraction != listener.mInteraction || own->mState.mSpeech != listener.mSpeech
            || other->mState.mInteraction || other->mState.mSpeech)
            throw std::runtime_error("Private voice lost its speaker or leaked to another player");

        auto pose = makeMovement({ 1, { .mSneak = true, .mStance = LuaV2::Stance::Spell, .mThirdPerson = true } });
        const auto input = readMovement(pose);
        if (!input || !input->mInput.mSneak || input->mInput.mStance != LuaV2::Stance::Spell || !input->mInput.mThirdPerson)
            throw std::runtime_error("Failed to transmit actor stance");
        pose[headerSize + 6] = 24;
        if (readMovement(pose))
            throw std::runtime_error("Invalid stance accepted");

        const LuaV2::ObjectState character{
            .mId = "private-id", .mKind = LuaV2::Kind::Character, .mParent = "player:2"
        };
        const auto remote = readObjectUpdate(makeObjectUpdate(character, false, "other"));
        const auto removed = readObjectUpdate(makeObjectUpdate(character, true, "other"));
        if (!remote || !removed || !removed->mRemoved || remote->mState.mId == character.mId
            || remote->mState.mId != removed->mState.mId)
            throw std::runtime_error("Invalid remote character identity");
    }

    void verifyClassStats(const LuaV2::RecordCatalog& records)
    {
        // ClassStats indexes the character service's skill and attribute tables by exact spelling.
        std::size_t playable = 0;
        for (const auto& [id, record] : records.collection("Classes"))
        {
            if (!std::get<bool>(record.mFields.at("IsPlayable")))
                continue;
            ++playable;
            const auto& favorites = record.mArrays.at("FavoriteAttributes");
            if (favorites.size() != 2)
                throw std::runtime_error("Invalid favorite attributes for " + id);
            for (const auto& value : favorites)
            {
                const auto& name = std::get<std::string>(value);
                const int index = ESM::Attribute::refIdToIndex(ESM::RefId::stringRefId(name));
                if (index < 0 || ESM::Attribute::indexToRefId(index).getRefIdString() != name)
                    throw std::runtime_error("Unresolved class attribute for " + id + ": " + name);
            }
            for (const auto* group : { "MajorSkills", "MinorSkills" })
            {
                const auto& skills = record.mArrays.at(group);
                if (skills.size() != 5)
                    throw std::runtime_error("Invalid class skills for " + id);
                for (const auto& value : skills)
                {
                    const auto& name = std::get<std::string>(value);
                    const auto* skill = records.find(name, "Skills");
                    if (!skill || skill->mId != name)
                        throw std::runtime_error("Unresolved class skill for " + id + ": " + name);
                }
            }
        }
        if (!playable)
            throw std::runtime_error("Missing playable classes");
        std::cout << "Verified class selection stats for " << playable << " playable classes.\n";
    }

    void verifyAnalogMovement()
    {
        using namespace Network;
        WorldSession world({}, 42);
        world.startObjects();
        SessionScripts server(world);
        const auto* player = world.createCharacter(AccountId::generate(), "Player");
        world.addPlayer(*player);

        const auto id = player->mActor.mId;
        // A small stick deflection covers half a world unit per tick.
        const LuaV2::Movement input{ .mForward = -0.03125f, .mRight = 0.03125f };
        const auto first = world.stepPlayer(id, MovementIntent{ 1, input }, server.movement(), 0.05);
        const auto replay = world.stepPlayer(id, MovementIntent{ 1, input }, server.movement(), 0.05);
        const auto second = world.stepPlayer(id, MovementIntent{ 2, input }, server.movement(), 0.05);
        if (!first || first->mX != 0 || first->mY != 0 || replay || !second || second->mX != 1 || second->mY != -1)
            throw std::runtime_error("Sub-unit analog movement lost or applied twice");

        const auto node = world.graph()->find("actor:" + std::to_string(id));
        world.graph()->setAttribute(node, "PlayerControlsDisabled", true, true);
        LuaV2::Movement look{ .mForward = 1, .mRight = 1, .mRun = true, .mJump = true, .mYaw = 1, .mPitch = -0.5f };
        const auto turned = world.stepPlayer(id, MovementIntent{ 3, look }, server.movement(), 0.05);
        if (!turned || turned->mX != second->mX || turned->mY != second->mY || turned->mYaw != look.mYaw
            || turned->mPitch != look.mPitch || node->mState.mAttributes.at("Running") != LuaV2::Value(false))
            throw std::runtime_error("Disabling movement must leave looking available");

        world.graph()->setAttribute(node, "PlayerLookingDisabled", true, true);
        look.mYaw = 2;
        look.mPitch = 0;
        const auto locked = world.stepPlayer(id, MovementIntent{ 4, look }, server.movement(), 0.05);
        if (!locked || locked->mYaw != turned->mYaw || locked->mPitch != turned->mPitch)
            throw std::runtime_error("Disabled looking accepted a new facing");
    }

    void verifyActivationValidation()
    {
        using namespace Network;
        WorldSession world({}, 42);
        world.startObjects();
        SessionScripts server(world);
        const auto* player = world.createCharacter(AccountId::generate(), "Player");
        world.addPlayer(*player);
        const auto actor = player->mActor.mId;
        const ActivationRequest request{ 42, 0, 1 };

        auto malformed = request;
        malformed.mFocus.mHit = Physics::Point{ std::numeric_limits<float>::infinity(), 0, 0 };
        if (readActivation(makeActivation(malformed)))
            throw std::runtime_error("Accepted non-finite activation aim");

        const auto expectRejected = [&](LuaV2::ActivationFailure expected) {
            LuaV2::ActivationFailure failure{};
            const auto outcome = world.activate(actor, request, server.activation(), {}, &failure);
            if (outcome != LuaV2::ActivationDecision::Reject || failure != expected || world.door() != DoorState{ 42 })
                throw std::runtime_error("Invalid activation mutated the world");
        };
        for (std::uint32_t sequence = 1; sequence <= 7; ++sequence)
            world.stepPlayer(actor, MovementIntent{ sequence, { 0, 1, true } }, server.movement(), 0.05);
        expectRejected(LuaV2::ActivationFailure::Reach);
        world.removePlayer(actor);
        expectRejected(LuaV2::ActivationFailure::Unavailable);
    }

    void verifyDoor(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Client& first, Client& second, Network::WorldSession world)
    {
        const auto initial = world.door();
        std::size_t firstUpdates = 0;
        std::size_t secondUpdates = 0;
        const auto verifyBoth = [&](Network::DoorState expected) {
            waitFor(
                transport, server,
                [&] {
                    first.poll();
                    second.poll();
                    return first.doorUpdates() > firstUpdates && second.doorUpdates() > secondUpdates;
                },
                "Timed out waiting for both door snapshots");
            if (first.door() != expected || second.door() != expected)
                throw std::runtime_error("Door snapshots differ from the expected authoritative state");
            firstUpdates = first.doorUpdates();
            secondUpdates = second.doorUpdates();
        };

        using enum LuaV2::ActivationDecision;
        auto getResult = [&](Client& client, std::uint32_t sequence, std::uint32_t target) {
            std::optional<Network::ActivationResult> result;
            waitFor(
                transport, server,
                [&] {
                    client.poll();
                    result = client.takeActivationResult();
                    return result.has_value();
                },
                "Missing private activation result");
            if (result->mSequence != sequence || result->mTarget != target)
                throw std::runtime_error("Mismatched activation result");
            return result->mDecision;
        };

        const auto one = first.world()->observe();
        const auto two = second.world()->observe();
        const auto expectActivation = [&](std::string_view action) {
            for (const auto& inbox : { one, two })
            {
                if (inbox->mActivations.size() != 1 || inbox->mActivations.front().mAction != action
                    || inbox->mActivations.front().mTarget != std::to_string(initial.mId)
                    || inbox->mActivations.front().mActor.empty())
                    throw std::runtime_error("Expected one matching activation per observer");
                inbox->mActivations.clear();
            }
        };

        verifyBoth(initial);
        first.send(Network::makeActivation({ initial.mId, initial.mRevision, 1 }));
        const Network::DoorState opened{ initial.mId, 1, true };
        verifyBoth(opened);
        expectActivation("Open");
        if (getResult(first, 1, initial.mId) != Standard || second.takeActivationResult())
            throw std::runtime_error("Expected private feedback only for the initiating player");

        // Even a retry that guesses the new revision cannot reuse its sequence.
        first.send(Network::makeActivation({ initial.mId, opened.mRevision, 1 }));
        second.send(Network::makeActivation({ 0, opened.mRevision, 1 }));
        if (getResult(first, 1, initial.mId) != Reject || getResult(second, 1, 0) != Reject)
            throw std::runtime_error("Accepted a replay or unknown target");
        first.send(Network::makeActivation({ initial.mId, initial.mRevision, 2 }));
        if (getResult(first, 2, initial.mId) != Reject || first.doorUpdates() != firstUpdates
            || second.doorUpdates() != secondUpdates)
            throw std::runtime_error("Rejected requests changed the world");

        first.send(Network::makeActivation({ opened.mId, opened.mRevision, 3 }));
        second.send(Network::makeActivation({ opened.mId, opened.mRevision, 2 }));
        const Network::DoorState closed{ opened.mId, 2, false };
        verifyBoth(closed);
        expectActivation("Close");
        const auto a = getResult(first, 3, opened.mId);
        const auto b = getResult(second, 2, opened.mId);
        if (!((a == Standard && b == Reject) || (a == Reject && b == Standard)))
            throw std::runtime_error("Competing requests must commit exactly once");

        Client late(transport, port, Network::makeHello(world.fingerprint(), Network::AccountId::generate()));
        const auto newcomer = late.world()->observe();
        waitFor(
            transport, server, [&] { return admitted(late) && late.door() == closed; },
            "Late client did not receive the committed door state");
        if (!newcomer->mActivations.empty())
            throw std::runtime_error("Late join replayed an activation");
        auto wrongFingerprint = world.fingerprint();
        wrongFingerprint[0] ^= 1;
        verifyRejected(transport, server, port, wrongFingerprint);
        std::cout << "Door " << initial.mId
                  << " replicated to two clients, rejected stale and unknown requests, and resynced a late join.\n";
    }

    void verifyAdmission(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Network::ContentFingerprint fingerprint, Network::AccountId account, const Client& first, const Client& second)
    {
        const auto one = first.assignment();
        const auto two = second.assignment();
        if (!one || !two || one->mWorld != two->mWorld || one->mCharacter == two->mCharacter)
            throw std::runtime_error("Clients must receive distinct characters in the same world");

        auto hello = Network::makeHello(fingerprint, account);
        Client duplicate(transport, port, hello);
        waitFor(
            transport, server, [&] { return closedWithReason(duplicate, "Account already connected"); },
            "An active account was admitted twice");
        if (duplicate.connected())
            throw std::runtime_error("Duplicate account received a successful welcome");

        hello[Network::accountOffset + 8] = 0;
        Client invalid(transport, port, hello);
        waitFor(
            transport, server, [&] { return closedWithReason(invalid, "Invalid account ID"); },
            "Server accepted a malformed account");
    }

    void verifyReplicatedJump(Network::Transport& transport, std::optional<Network::Server>& server,
        Client& first, Client& second)
    {
        const auto actor = first.assignment()->mActor;
        const auto start = first.actors().at(actor);
        const LuaV2::Movement facing{ .mYaw = 0.75f, .mPitch = -0.25f };
        auto jump = facing;
        jump.mJump = true;
        first.send(Network::makeMovement({ start.mMovementSequence + 1, jump }));
        first.send(Network::makeMovement({ start.mMovementSequence + 2, facing }));
        const auto agree = [&](bool airborne) {
            first.poll();
            second.poll();
            const auto& current = first.actors().at(actor);
            return second.actors().contains(actor) && second.actors().at(actor) == current
                && current.mMovementSequence > start.mMovementSequence
                && current.mYaw == facing.mYaw && current.mPitch == facing.mPitch
                && (airborne ? current.mZ > start.mZ && current.mInertia.mZ > 0 && !current.mGrounded
                             : std::abs(current.mZ - start.mZ) <= 1 && current.mInertia.mZ == 0 && current.mGrounded);
        };
        waitFor(transport, server, [&] { return agree(true); }, "No replicated jump");
        waitFor(transport, server, [&] { return agree(false); }, "No replicated landing");
        std::cout << "Both clients observed jump and landing.\n";
    }

    void verifyMovement(Network::Transport& transport, std::optional<Network::Server>& server, std::uint16_t port,
        Client& first, Client& second, Network::ContentFingerprint fingerprint)
    {
        waitFor(
            transport, server,
            [&] {
                first.poll();
                second.poll();
                return first.actorId() && second.actorId() && first.actors().size() == 2
                    && first.actors() == second.actors();
            },
            "Clients did not receive both player spawns");
        const auto firstId = *first.actorId();
        const auto secondId = *second.actorId();
        if (firstId == secondId)
            throw std::runtime_error("Players share an actor ID");

        const auto attacker = "actor:" + std::to_string(firstId);
        first.send(Network::makeCombatRequest({ 2, LuaV2::CombatAction::Cast, "unknown-spell" }));
        const auto rejected = [&](Client& client) {
            const auto actor = client.world()->find(attacker);
            if (!actor)
                return false;
            const auto& values = actor->mState.mAttributes;
            return values.contains("LastCombatRequest") && values.at("LastCombatRequest") == LuaV2::Value(2.0)
                && values.contains("CombatAccepted") && values.at("CombatAccepted") == LuaV2::Value(false);
        };
        waitFor(transport, server, [&] {
            first.poll();
            second.poll();
            return rejected(first) && rejected(second);
        }, "Combat rejection did not reach both players");

        // An otherwise valid attack must not reuse a rejected cast's sequence.
        first.send(Network::makeCombatRequest({ 2, LuaV2::CombatAction::Attack, {} }));
        first.send(Network::makeCombatRequest({ 1, LuaV2::CombatAction::Attack, {} }));
        const auto firstMove = Network::makeMovement({ 1, { 0, 1, true } });
        first.send(firstMove);
        first.send(firstMove);
        second.send(Network::makeMovement({ 1, { -1, 0, true } }));
        const auto expectBoth = [&](Network::ActorState firstState, Network::ActorState secondState,
                                    std::optional<Network::ActorId> removed = {}) {
            waitFor(
                transport, server,
                [&] {
                    first.poll();
                    second.poll();
                    return first.actors() == second.actors() && first.actors().at(firstId) == firstState
                        && first.actors().at(secondId) == secondState
                        && (!removed || !first.actors().contains(*removed));
                },
                "Clients disagree with the authoritative player positions");
        };
        expectBoth({ firstId, 10, 0, 1 }, { secondId, 0, -10, 1 });

        if (!rejected(first) || !rejected(second))
            throw std::runtime_error("Stale combat request replaced the last result");

        const auto checkAttack = [&](const std::string& phase, double sequence) {
            const auto matches = [&](Client& client) {
                const auto& attrs = client.world()->find(attacker)->mState.mAttributes;
                if (attrs.at("LastCombatRequest") != LuaV2::Value(sequence))
                    return false;
                if (phase.empty())
                    return !attrs.contains("AttackPhase");
                return attrs.contains("AttackPhase") && attrs.at("AttackPhase") == LuaV2::Value(phase);
            };
            waitFor(transport, server, [&] {
                first.poll();
                second.poll();
                return matches(first) && matches(second);
            }, "Attack state did not converge on both clients");
        };
        first.send(Network::makeCombatRequest({ 3, LuaV2::CombatAction::BeginAttack, "slash" }));
        checkAttack("Hold", 3);
        first.send(Network::makeCombatRequest({ 4, LuaV2::CombatAction::ReleaseAttack, {} }));
        checkAttack("Strike", 4);
        first.send(Network::makeCombatRequest({ 5, LuaV2::CombatAction::BeginAttack, "thrust" }));
        checkAttack("Hold", 5);
        first.send(Network::makeCombatRequest({ 6, LuaV2::CombatAction::ReleaseAttack, {} }));
        checkAttack("", 6);
        first.send(Network::makeCombatRequest({ 7, LuaV2::CombatAction::BeginAttack, "chop" }));
        first.send(Network::makeCombatRequest({ 8, LuaV2::CombatAction::ReleaseAttack, {} }));
        checkAttack("", 8);

        // A replay changes direction deliberately. Its sequence still makes it stale.
        first.send(Network::makeMovement({ 1, { 0, -1, true } }));
        const auto replayWindow = Clock::now() + std::chrono::milliseconds(150);
        waitFor(
            transport, server,
            [&] {
                first.poll();
                second.poll();
                const Network::ActorState expected{ firstId, 10, 0, 1 };
                if (first.actors().at(firstId) != expected || second.actors().at(firstId) != expected)
                    throw std::runtime_error("A replay changed the player's position");
                return Clock::now() >= replayWindow;
            },
            "Could not verify replay handling");
        first.send(Network::makeMovement({ 2, { 1, 1, true } }));
        const Network::ActorState firstPosition{ firstId, 18, 7, 2 };
        const Network::ActorState secondPosition{ secondId, 0, -10, 1 };
        expectBoth(firstPosition, secondPosition);

        const auto hello = Network::makeHello(fingerprint, Network::AccountId::generate());
        Client late(transport, port, hello);
        waitFor(
            transport, server,
            [&] {
                late.poll();
                return late.actorId() && late.actors().size() == 3 && late.actors().at(firstId) == firstPosition
                    && late.actors().at(secondId) == secondPosition;
            },
            "Late client did not receive current actor positions");
        const auto lateId = *late.actorId();
        auto malformed = Network::makeMovement({ 1, {} });
        malformed[Network::headerSize + 5] = 255;
        late.send(malformed);
        waitFor(
            transport, server, [&] { return closedWithReason(late, "Unsupported world request"); },
            "Server accepted movement beyond the input range");
        expectBoth(firstPosition, secondPosition, lateId);
        Client returning(transport, port, hello);
        waitFor(transport, server, [&] { return admitted(returning); }, "A disconnected player could not return");
        const auto previous = late.assignment();
        const auto current = returning.assignment();
        if (!previous || !current || current->mWorld != previous->mWorld || current->mCharacter != previous->mCharacter
            || current->mActor == previous->mActor)
            throw std::runtime_error("Reconnecting must reuse the character with a new actor ID");
        std::cout << "Two clients agreed on authoritative movement, replay handling, and player lifecycle.\n";
    }
}

static void verifyGroundPlacement(Network::WorldSession& world, const LuaV2::ObjectPtr& actor)
{
    using Action = LuaV2::InventoryAction;
    const auto graph = world.graph();
    const auto& viewer = actor->mState;
    // Looking down at the floor, the surface lies beyond the base activation distance
    // from the eye, but within reach of the actor's collision perimeter.
    if (!graph->mTravel(actor, { "Seyda Neen, Census and Excise Office", { 74, -379, 193 }, 0, true })
        || viewer.mPosition.mX != 74 || viewer.mPosition.mY != -379)
        throw std::runtime_error("Cannot approach the Census Office floor");
    const auto floor = graph->mInteractionRay(actor, { -74, -316, 210 }, { -74, -316, 180 });
    if (!floor)
        throw std::runtime_error("Missing floor under platter");

    const auto original = graph->find("119554");
    if (!original)
        throw std::runtime_error("Missing Limeware Platter");
    auto platter = world.inventory().prototype(original->mState.mRecord);
    platter.mId = "platter-test";
    platter.mParent = "inventory:" + viewer.mId;
    const auto item = world.inventory().place(std::move(platter));
    const auto& state = item->mState;
    LuaV2::InventoryRequest drop{ Action::Drop, state.mId, {}, {}, 1, state.mRevision };
    drop.mFocus.mHit = floor->mPosition;
    if (!graph->mExecuteInventory(viewer.mId, drop, false) || state.mParent != viewer.mParent)
        throw std::runtime_error("Could not place the platter within reach");

    LuaV2::InventoryRequest take{ Action::Pickup, state.mId, "inventory:" + viewer.mId, {}, 1, state.mRevision };
    take.mDestinationRevision = graph->find(take.mDestination)->mState.mRevision;
    take.mFocus.mHit = state.mPosition;
    auto distant = viewer;
    distant.mPosition.mX += 50;
    if (world.inventory().mInReach(distant, state, take.mFocus))
        throw std::runtime_error("Could reach the platter from too far away");
    if (!graph->mExecuteInventory(viewer.mId, take, false) || state.mParent != take.mDestination)
        throw std::runtime_error("Could not retrieve the platter without moving");

    // Keep the same real surface and shorten normal reach so both operations need magic.
    const float normal = graph->mActivationDistance;
    graph->mActivationDistance = 100;
    drop.mRevision = state.mRevision;
    if (graph->mExecuteInventory(viewer.mId, drop, false))
        throw std::runtime_error("Distant placement accepted without Telekinesis");

    graph->setAttribute(actor, "Telekinesis", 3., true);
    graph->setAttribute(actor, "ConstantTelekinesis", 2., true);
    if (graph->interactionReach(viewer, viewer) != 100)
        throw std::runtime_error("Telekinesis extended actor interaction");
    LuaV2::ObjectState door;
    door.mKind = LuaV2::Kind::Door;
    door.mId = "test-reach-door";
    door.mParent = viewer.mParent;
    const auto target = graph->put(std::move(door));
    if (graph->interactionReach(viewer, target->mState) != 210)
        throw std::runtime_error("Telekinesis should add 22 units per foot");
    graph->setAttribute(target, "Teleport", true, true);
    if (graph->interactionReach(viewer, target->mState) != 100)
        throw std::runtime_error("Telekinesis allowed remote travel");
    for (const auto* flag : { "Locked", "Trapped" })
    {
        graph->setAttribute(target, flag, true, true);
        if (graph->interactionReach(viewer, target->mState) != 210)
            throw std::runtime_error("Telekinesis did not reach a locked or trapped door");
        graph->setAttribute(target, flag, std::nullopt, true);
    }
    graph->remove(target->mState.mId);

    if (!graph->mExecuteInventory(viewer.mId, drop, false) || state.mParent != viewer.mParent)
        throw std::runtime_error("Could not place the platter with Telekinesis");
    take.mRevision = state.mRevision;
    take.mDestinationRevision = graph->find(take.mDestination)->mState.mRevision;
    take.mFocus.mHit = state.mPosition;
    graph->setAttribute(actor, "Telekinesis", std::nullopt, true);
    if (graph->mExecuteInventory(viewer.mId, take, false))
        throw std::runtime_error("Expired Telekinesis still extended pickup");
    graph->setAttribute(actor, "Telekinesis", 3., true);
    if (!graph->mExecuteInventory(viewer.mId, take, false) || state.mParent != take.mDestination)
        throw std::runtime_error("Could not retrieve the platter with Telekinesis");
    graph->setAttribute(actor, "Telekinesis", std::nullopt, true);
    graph->setAttribute(actor, "ConstantTelekinesis", std::nullopt, true);
    graph->mActivationDistance = normal;
    std::cout << "Verified Telekinesis reach for placement, pickup, actors and doors.\n";
    if (!graph->mExecuteInventory(viewer.mId, { Action::Destroy, state.mId, {}, {}, 1, state.mRevision }, true))
        throw std::runtime_error("Could not clean up platter test item");
    std::cout << "Placed and recovered a Limeware Platter without moving.\n";
}

static void verifyBookshelf(Network::WorldSession& world, const LuaV2::ObjectPtr& actor, const LuaV2::ObjectPtr& player)
{
    // The bookshelf uses a solid movement hull across all three open shelves.
    auto graph = world.graph();
    if (!graph->mTravel(actor, { "Seyda Neen, Census and Excise Office", { 416, 890, 315 - actor->mState.mBounds.mHeight } }))
        throw std::runtime_error("Cannot approach the Census Office bookshelf");
    const auto& viewer = actor->mState;
    const Physics::Point eyes{ 416, 890, 315 };
    const auto& inventory = world.inventory();
    for (const auto* ref : { "483189", "119601", "321386", "119617" })
    {
        const auto objectOnShelf = graph->find(ref);
        if (!objectOnShelf || !objectOnShelf->mState.mStack)
            throw std::runtime_error(std::string("Missing shelf item ") + ref);
        const auto& item = objectOnShelf->mState;
        auto hit = item.mPosition;
        hit.mY -= 2;
        if (inventory.mCellLineOfSight(viewer, eyes, hit, item.mNetworkId))
            throw std::runtime_error("Expected movement hull across the shelf");
        if (!inventory.mInReach(viewer, item, { 0, hit }))
            throw std::runtime_error(std::string("Shelf blocked reachable item ") + ref);
        auto behind = viewer;
        behind.mPosition.mY = 1045;
        if (inventory.mInReach(behind, item, { 0, hit }))
            throw std::runtime_error("Reached through the back of the shelf");
        auto distant = viewer;
        distant.mPosition.mY -= 300;
        if (inventory.mInReach(distant, item, { 0, eyes }))
            throw std::runtime_error("Out-of-range item accepted");
    }

    const auto& book = graph->find("483189")->mState;
    LuaV2::InventoryRequest read{ LuaV2::InventoryAction::Pickup, book.mId, {}, {}, 1, book.mRevision };
    read.mFocus.mHit = book.mPosition;
    read.mFocus.mHit->mY -= 2;
    const auto& page = player->mState.mInteraction;
    if (!graph->mExecuteInventory(viewer.mId, read, false) || !page || page->mTarget != book.mId)
        throw std::runtime_error("Could not open The Firmament on the bookshelf");
    world.updateInteraction(viewer.mNetworkId, LuaV2::InteractionChoice{ page->mRevision, 0 });
    if (page || book.mParent != viewer.mParent)
        throw std::runtime_error("Closing the book should leave it on the shelf");
    // Place a carried item on the shelf, then take it again through the open front.
    const auto surface = graph->mInteractionRay(actor, { 416, 978, 315 }, { 416, 978, 268 });
    if (!surface || surface->mNormal.mZ < 0.87f)
        throw std::runtime_error("No shelf surface next to the goblets");
    auto bread = inventory.prototype("record:ingred_bread_01");
    bread.mId = "shelf-test";
    bread.mParent = "inventory:" + viewer.mId;
    const auto stack = world.inventory().place(std::move(bread));
    LuaV2::InventoryRequest drop{ LuaV2::InventoryAction::Drop, stack->mState.mId, {}, {}, 1, stack->mState.mRevision };
    drop.mFocus.mHit = surface->mPosition;
    if (!graph->mExecuteInventory(viewer.mId, drop, false) || stack->mState.mParent != viewer.mParent
        || std::abs(stack->mState.mPosition.mZ - surface->mPosition.mZ) > 10)
        throw std::runtime_error("Could not place bread on the Census Office shelf");
    LuaV2::InventoryRequest take{ LuaV2::InventoryAction::Pickup, stack->mState.mId, {}, {}, 1, stack->mState.mRevision };
    take.mFocus.mHit = stack->mState.mPosition;
    if (!graph->mExecuteInventory(viewer.mId, take, false))
        throw std::runtime_error("Could not recover the placed bread");
    if (!graph->mExecuteInventory(viewer.mId, { LuaV2::InventoryAction::Destroy, stack->mState.mId, {}, {}, 1,
            stack->mState.mRevision }, true))
        throw std::runtime_error("Could not clean up shelf test item");
    std::cout << "Read The Firmament and placed and recovered bread on the Census Office shelf.\n";
}

static void verifyDaggerTutorial(Network::WorldSession& world, Network::SessionScripts& runtime,
    Network::ActorId id, const LuaV2::ObjectPtr& player, const LuaV2::ObjectPtr& actor)
{
    using Action = LuaV2::InventoryAction;
    const auto graph = world.graph();
    const auto dagger = graph->find("119577");
    if (!dagger || dagger->mState.mRecord != "record:chargen dagger" || !dagger->mState.mStack
        || !graph->mTravel(actor, { "Seyda Neen, Census and Excise Office", { 520, 640, 210 } }))
        throw std::runtime_error("Cannot approach the Census Office tutorial dagger");

    const auto& item = dagger->mState;
    const auto& page = player->mState.mInteraction;
    const auto execute = [&](Action action, std::string slot = {}) {
        LuaV2::InventoryRequest request{ action, item.mId, {}, slot, 1, item.mRevision };
        if (action == Action::Pickup)
            request.mFocus.mHit = item.mPosition;
        return graph->mExecuteInventory(actor->mState.mId, request, false);
    };
    if (!execute(Action::Pickup) || item.mParent != "inventory:" + actor->mState.mId || !page
        || page->mText.find("Equip the dagger") == std::string::npos)
        throw std::runtime_error("Missing dagger pickup instructions");
    world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 1 });
    if (execute(Action::Use, "Helmet") || !item.mStack->mSlot.empty() || page)
        throw std::runtime_error("Invalid dagger slot changed the equipment or tutorial");

    // Dropping an inventory item on the paper doll sends Use with a proposed slot.
    if (!execute(Action::Use, "CarriedRight") || item.mStack->mSlot != "CarriedRight"
        || graph->find("equipment:" + actor->mState.mId)->mState.mSlots.at("CarriedRight") != item.mRecord)
        throw std::runtime_error("The paper doll could not equip the tutorial dagger");
    runtime.step(0.05);
    if (!page || page->mText.find("^#{sReady_Weapon}") == std::string::npos || page->mText.find("hold and release") == std::string::npos)
        throw std::runtime_error("Missing ready and swing instructions: " + (page ? page->mText : "no prompt"));
    world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 1 });

    const auto& locals = actor->mMechanics.at("MWScript");
    const auto key = "object/" + item.mId + "/chargendagger/onpcequip";
    if (!execute(Action::Unequip, "CarriedRight") || locals.at(key) != LuaV2::Value(0.)
        || !execute(Action::Equip, "CarriedRight") || locals.at(key) != LuaV2::Value(1.))
        throw std::runtime_error("OnPCEquip did not track the equipped dagger");
    runtime.step(0.05);
    if (page || !execute(Action::Unequip, "CarriedRight"))
        throw std::runtime_error("Repeated the dagger tutorial or failed to unequip");
    std::cout << "Equipped the Census Office dagger and completed both tutorial prompts once.\n";
}

static void verifyPlatterTheft(Network::WorldSession& world, Network::SessionScripts& runtime,
    Network::ActorId id, const LuaV2::ObjectPtr& player, const LuaV2::ObjectPtr& actor)
{
    const auto graph = world.graph();
    const auto platter = graph->find("119554");
    const auto guard = graph->find("172857");
    if (!platter || platter->mState.mRecord != "record:misc_lw_platter" || !guard)
        throw std::runtime_error("Missing Limeware Platter or Census Office guard");

    for (const auto topic : { "hit", "attack" })
    {
        const auto line = graph->mVoice(guard, actor, topic, 55);
        if (line.mPath.empty() || line.mSubtitle.empty())
            throw std::runtime_error(std::string("Missing Census Office guard voice or subtitle for ") + topic);
    }

    // The desk between the witnesses and this shelf blocks waist-level rays.
    if (!graph->mTravel(actor, { "Seyda Neen, Census and Excise Office", { 164, -403, 210 } }))
        throw std::runtime_error("Cannot approach the Limeware Platter");
    // Use real sneak input and the office geometry. Guarantee concealment for this
    // check, then remove it and stand up for the normal witnessed theft below.
    auto sequence = world.players().at(id).mActor.mMovementSequence;
    graph->setAttribute(actor, "Chameleon", 1000., true);
    world.stepPlayer(id, Network::MovementIntent{ ++sequence, { .mSneak = true } }, runtime.movement(), 0.05);
    runtime.step(0.05);
    const auto& flags = actor->mState.mAttributes;
    if (!flags.contains("SneakUndetected") || flags.at("SneakUndetected") != LuaV2::Value(true))
        throw std::runtime_error("Census Office sneak indicator missing under guaranteed concealment");
    graph->setAttribute(actor, "Chameleon", std::nullopt, true);
    world.stepPlayer(id, Network::MovementIntent{ ++sequence, {} }, runtime.movement(), 0.05);
    runtime.step(0.05);
    if (flags.contains("SneakUndetected"))
        throw std::runtime_error("Census Office sneak indicator remained after standing up");

    const auto firstEvent = graph->mReplication.mOutgoing.size();
    const LuaV2::InventoryRequest pickup{ LuaV2::InventoryAction::Pickup, platter->mState.mId, {}, {}, 1,
        platter->mState.mRevision };
    if (!graph->mExecuteInventory(actor->mState.mId, pickup, false)
        || !actor->mMechanics.contains("Stolen/misc_lw_platter")
        || actor->mState.mAttributes.at("Bounty") != LuaV2::Value(650.) || !guard->mPrivate.contains("Pursuing"))
        throw std::runtime_error("The Census Office guard did not pursue the player for stealing the Limeware Platter");

    const auto projected = graph->mReplication.project(platter->mState, player);
    const auto other = std::make_shared<LuaV2::Node>();
    other->mState.mId = "player:observer";
    other->mState.mActor = guard->mState.mId;
    const auto observer = graph->mReplication.project(platter->mState, other);
    if (!projected.mViewerData.contains("Stolen") || observer.mViewerData.contains("Stolen")
        || !platter->mState.mViewerData.empty())
        throw std::runtime_error("Stolen item history was missing or leaked between viewers");

    const auto& events = graph->mReplication.mOutgoing;
    if (std::none_of(events.begin() + firstEvent, events.end(),
            [](const auto& event) { return event.mName == "Numidium.Voice"; }))
        throw std::runtime_error("No spatial voice response to witnessed theft");

    // Let the guard navigate around the desk and initiate the warning himself.
    const auto post = guard->mState.mPosition;
    const auto& movement = guard->mState.mAttributes;
    const auto running = [&] { return movement.contains("Running") && movement.at("Running") == LuaV2::Value(true); };
    bool pursuedAtRun = false;
    for (int tick = 0; tick < 300; ++tick)
    {
        world.stepPlayer(id, {}, runtime.movement(), 0.05);
        runtime.step(0.05);
        pursuedAtRun |= running() && movement.at("Locomotion") == LuaV2::Value(std::string("runforward"));
        world.updateInteraction(id, {});
        const auto& page = player->mState.mInteraction;
        if (!page)
            continue;
        if (page->mTarget == "mwscript:Message" && page->mOptions.size() == 1)
        {
            world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 1 });
            continue;
        }
        if (page->mTarget != guard->mState.mId || page->mText.find("released") == std::string::npos
            || actor->mState.mAttributes.at("Bounty") != LuaV2::Value(0.)
            || actor->mMechanics.contains("Stolen/misc_lw_platter"))
            throw std::runtime_error("Wrong character creation theft result: " + page->mText);
        if (!pursuedAtRun || running())
            throw std::runtime_error("Guard did not run to the player and stop for dialogue");
        const auto stopped = guard->mState.mPosition;
        for (int i = 0; i < 10; ++i)
            runtime.step(0.05);
        if (std::hypot(guard->mState.mPosition.mX - stopped.mX, guard->mState.mPosition.mY - stopped.mY) > 1)
            throw std::runtime_error("Guard left during the warning dialogue");
        world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 0 });
        bool walked = false;
        for (int i = 0; i < 300; ++i)
        {
            world.stepPlayer(id, {}, runtime.movement(), 0.05);
            runtime.step(0.05);
            if (running())
                throw std::runtime_error("Guard ran back instead of walking");
            walked |= movement.at("Locomotion") == LuaV2::Value(std::string("walkforward"));
            const auto& pos = guard->mState.mPosition;
            if (walked && !guard->mMechanics.contains("ReturnTravel")
                && std::hypot(pos.mX - post.mX, pos.mY - post.mY) <= 32)
            {
                std::cout << "Guard ran after the Limeware Platter thief, gave the warning and walked back to his post.\n";
                return;
            }
        }
        const auto& pos = guard->mState.mPosition;
        throw std::runtime_error("Census Office guard did not return to post, distance "
            + std::to_string(std::hypot(pos.mX - post.mX, pos.mY - post.mY)));
    }
    throw std::runtime_error("Guard did not reach the player at the Limeware Platter shelf");
}

// Jump beside the wooden pillar in the Census Office. A zero-fraction
// side contact used to pin the player after the first airborne tick.
static void verifyPillarJump(const Physics::Cast& cast)
{
    Physics::CharacterSettings settings;
    settings.mExtraSteps = true;
    settings.mUpwardEscape = 0.004f;
    const Physics::SweepWorld office(cast, settings, {});
    Physics::CharacterMotion motion{ .mPosition = { 342, 805, 193 }, .mIsOnGround = true };
    Physics::RecoveryState recovery;
    for (int tick = 0; tick < 100; ++tick)
    {
        const Misc::Vec3f input(0, tick >= 80 ? 140.f : 0.f, tick == 0 ? 341.261f : 0.f);
        Physics::recoverCharacter(office, settings, motion, recovery, input, 0, 0);
        Physics::moveCharacter(office, settings, motion, Physics::characterVelocity(motion, input, 0, 0),
            1.f / 60);
        if (tick == 10 && (motion.mIsOnGround || motion.mPosition.z() < 230))
            throw std::runtime_error("Jump caught on the Census Office pillar");
        if (tick == 79 && (!motion.mIsOnGround || std::abs(motion.mPosition.z() - 193) > 0.1f))
            throw std::runtime_error("Failed to land beside the Census Office pillar");
    }
    if (motion.mPosition.y() < 825)
        throw std::runtime_error("Cannot walk away from the Census Office pillar");
}

// Optional integration check against the user's unmodified Morrowind content.
void verifyIntroduction(const std::filesystem::path& data, bool normaliseRaceSpeed)
{
    using namespace Network;
    Content::Config config{ { data / "Morrowind.esm" }, "Esm3ExteriorCell:-2:-9" };
    config.mNormaliseRaceSpeed = normaliseRaceSpeed;
    config.mData = { data };
    config.mArchives = { "Morrowind.bsa" };
    auto world = Content::loadWorld(config);
    world.startObjects();
    auto graph = world.graph();
    // This prison transport marker is just outside the captain's door.
    const auto& exterior = *world.worldContent();
    constexpr std::uint32_t prisonMarker = 474482;
    if (std::ranges::find(exterior.mGeometry, prisonMarker, &Physics::Body::mId) != exterior.mGeometry.end())
        throw std::runtime_error("Invisible prison marker has a collision body");
    if (exterior.mDoors.contains(prisonMarker) || exterior.mPortals.contains(prisonMarker) || graph->find("474482"))
        throw std::runtime_error("Invisible prison marker can be activated");
    const auto& records = *graph->mRecords;
    const auto* bread = records.find("INGRED_BREAD_01", "Ingredients");
    if (!bread || !bread->mType->isA("ItemRecord") || !bread->mFields.contains("Icon")
        || records.collection("Apparatus").empty() || records.collection("Clothing").empty()
        || records.collection("Weapons").empty() || records.collection("BirthSigns").empty()
        || records.collection("Spells").empty() || records.collection("MagicEffects").empty()
        || !records.find("player", "NPCs") || !records.find("Imperial Prison Ship", "Cells"))
        throw std::runtime_error("Missing typed Morrowind records before world entry");
    verifyClassStats(records);
    LuaV2::RecordDraft remedy{ "Potions", {}, { { "Name", std::string("Ship medicine") } },
        { { { "EffectId", std::string("restorehealth") }, { "Duration", 3. }, { "Min", 4. } },
            { { "EffectId", std::string("FortifySkill") }, { "SkillId", std::string("alchemy") } },
            { { "EffectId", std::string("FortifyAttribute") }, { "AttributeId", std::string("strength") } } } };
    const auto potion = world.inventory().publishRecord(world.inventory().prepareRecord(remedy, true));
    const auto& effects = world.inventory().catalog().mMagic.at(potion->mState.mId).mEffects;
    if (effects.at(0).mId != "RestoreHealth" || effects.at(0).mMax != 4 || effects.at(0).mDuration != 3
        || effects.at(1).mStat != "Alchemy" || effects.at(2).mStat != "Strength")
        throw std::runtime_error("Runtime potion did not resolve the Morrowind magic effect");
    graph->mNewGame = true;
    SessionScripts runtime(world, SessionMode::Private);
    world.prepareSpawn(runtime.movement());
    const auto* account = world.createCharacter(AccountId::generate(), "Prisoner");
    world.addPlayer(*account);
    runtime.initializePlayer(account->mCharacter);
    const auto id = account->mActor.mId;
    const auto player = graph->find("player:" + std::to_string(id));
    const auto actor = graph->find(player->mState.mActor);
    if (actor->mState.mParent != "cell:Imperial Prison Ship")
        throw std::runtime_error("Expected the prison ship, found " + actor->mState.mParent);
    const auto stealBread = [&](std::string key) {
        auto loot = world.inventory().prototype("record:ingred_bread_01");
        loot.mId = key;
        loot.mParent = actor->mState.mParent;
        loot.mPosition = actor->mState.mPosition;
        loot.mPosition.mZ += 48;
        loot.mStack->mLegacy.mOwner = "socucius ergalla";
        world.inventory().place(std::move(loot));
        if (!world.inventory().execute(actor->mState.mId, { LuaV2::InventoryAction::Pickup, key, {}, {}, 1 }, false)
            || actor->mState.mAttributes.at("Bounty") == LuaV2::Value(0.))
            throw std::runtime_error("Census Office theft went unreported");
        for (const auto& [objectId, npc] : graph->objects())
            if (npc->mPrivate.contains("Pursuing"))
                return npc;
        throw std::runtime_error("No guard responded to Census Office theft");
    };
    int stage = 0;
    auto previous = actor->mState.mPosition;
    for (const auto* key : { "InventoryMenuEnabled", "MagicMenuEnabled", "StatsMenuEnabled", "MapMenuEnabled" })
        if (actor->mState.mAttributes.at(key) != LuaV2::Value(false))
            throw std::runtime_error("Unexpected menu before character generation");
    const auto travel = [&](const char* cell, LuaV2::Point pos) {
        if (!graph->mTravel(actor, { cell, pos }))
            throw std::runtime_error(std::string("Cannot reach ") + cell);
        ++stage;
    };
    const auto checkGangplankRails = [&](bool expected) {
        // Probe across the middle of the plank at waist height, from both overlapping exterior scenes.
        for (const auto* cell : { "cell:Esm3ExteriorCell:-2:-9", "cell:Esm3ExteriorCell:-1:-9" })
        {
            const auto& cast = graph->mCellCasts.at(cell);
            for (float side : { -1.f, 1.f })
            {
                const Physics::Point center{ -8693, -73234, 215 };
                const Physics::Point edge{ center.mX + side * 70, center.mY + side * 117, center.mZ };
                if (cast({ center, edge }).has_value() != expected)
                    throw std::runtime_error(std::string(expected ? "Missing" : "Lingering") + " gangplank rail in " + cell);
            }
        }
    };
    // Simulate Jiub's first two voice clips and time spent entering a name.
    // Only the name modal should pause the guard's eight-second MWScript timer.
    int answerAt = -1;
    int voiceCount = 0;
    int finishAt = 0;
    std::uint32_t voiceRevision = 0;
    // Speed 45, Strength 87 and 64.5 carried weight give 138.55 before male Imperial stride scaling.
    const double expectedSpeed = 138.55 * (normaliseRaceSpeed ? 1.0 : 1.25);
    int travelStart = -1;
    bool approachedDoorGuard = false;
    LuaV2::Point escortStart{};
    double peakSpeed = 0;
    for (int tick = 0; tick < 1800; ++tick)
    {
        // The first AITravel builds navigation tiles on background threads. Give
        // those jobs the same wall time as the live server during the speed test.
        // Keep the simulation ticks, measurement window and speed checks fixed.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
        world.stepPlayer(id, {}, runtime.movement(), 0.05);
        runtime.step(0.05);
        if (travelStart >= 0 && tick <= travelStart + 19)
            std::this_thread::sleep_until(deadline);
        if (const auto& line = player->mState.mSpeech)
        {
            if (line->mRevision != voiceRevision)
            {
                voiceRevision = line->mRevision;
                finishAt = tick;
                ++voiceCount;
                if (voiceCount == 1)
                {
                    const auto speaker = graph->find(line->mSpeaker);
                    if (!speaker || speaker->mState.mKind != LuaV2::Kind::NPC)
                        throw std::runtime_error("Jiub's voice has no spatial speaker");
                    const auto& flags = actor->mState.mAttributes;
                    if (flags.at("PlayerControlsDisabled") != LuaV2::Value(true)
                        || (flags.contains("PlayerLookingDisabled") && flags.at("PlayerLookingDisabled") == LuaV2::Value(true)))
                        throw std::runtime_error("Expected free look without movement during Jiub's greeting");
                    finishAt += 125;
                }
                else if (voiceCount == 2)
                    finishAt += 156;
                else
                    finishAt += 10;
            }
            if (tick >= finishAt)
                world.finishSpeech(id, voiceRevision);
        }
        if (const auto& page = player->mState.mInteraction)
        {
            if (answerAt < 0)
            {
                std::cout << tick << " " << page->mTarget << " " << page->mText << "\n";
                answerAt = tick;
                if (page->mTarget == "mwscript:Name")
                    answerAt += 40;
            }
            if (tick >= answerAt)
            {
                if (page->mTarget == "mwscript:Class")
                {
                    const auto interviewer = graph->find(page->mSpeaker);
                    if (!interviewer || interviewer->mState.mKind != LuaV2::Kind::NPC)
                        throw std::runtime_error("Class interview has no spatial speaker");
                    const auto& profile = actor->mState.mAttributes;
                    const auto head = std::get<std::string>(profile.at("Head"));
                    const auto hair = std::get<std::string>(profile.at("Hair"));
                    world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 2 });
                    if (!page || page->mTarget != "mwscript:Race")
                        throw std::runtime_error("Class Back did not reopen the race menu");
                    world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 1, {},
                        { "dark elf", "Female", head, hair } });
                    if (!page || page->mTarget != "mwscript:Class" || page->mSpeaker != interviewer->mState.mId)
                        throw std::runtime_error("Did not return to the same interviewer after editing the race");

                    LuaV2::InteractionChoice choice{ page->mRevision, 1, {}, { "Adventurer", "Test description",
                        "combat", "Strength", "Agility", "Block", "Armorer", "MediumArmor", "HeavyArmor",
                        "BluntWeapon", "LongBlade", "Axe", "Spear", "Athletics", "Block" } };
                    world.updateInteraction(id, readChoice(makeChoice(choice)));
                    if (!player->mState.mInteraction || actor->mMechanics.contains("MWClass"))
                        throw std::runtime_error("Accepted duplicate major and minor skills");
                    choice.mFields.back() = "Enchant";
                    if (normaliseRaceSpeed)
                        choice.mFields = { "acrobat" };
                    world.updateInteraction(id, readChoice(makeChoice(choice)));
                    if (!actor->mMechanics.contains("MWClass"))
                        throw std::runtime_error("Valid custom class was rejected");
                    const auto& selected = actor->mMechanics.at("MWClass");
                    if (page || profile.at("Class") != LuaV2::Value(choice.mFields.front()))
                        throw std::runtime_error("Class confirmation did not update the profile");
                    if (choice.mFields.size() > 1)
                    {
                        const auto inventory = graph->find("inventory:" + actor->mState.mId);
                        if (selected.at("Block") != LuaV2::Value(35.0) || selected.at("Enchant") != LuaV2::Value(15.0)
                            || selected.at("Strength") != LuaV2::Value(50.0) || inventory->mState.mCapacity != 250)
                            throw std::runtime_error("Custom class did not apply TES3 stat bonuses");
                    }
                    const auto projected = graph->mReplication.project(actor->mState, player);
                    const auto stats = projected.mMorrowind ? projected.mMorrowind->mStats : nullptr;
                    if (!stats || stats->size() != 35 || stats->at("Sneak").mProgress != 0
                        || stats->at("Block").mBase != std::get<double>(selected.at("Block"))
                        || stats->at("Strength").mBase != std::get<double>(selected.at("Strength")))
                        throw std::runtime_error("Character stats did not reflect the confirmed class");
                    std::cout << "Validated class selection: " << choice.mFields.front() << '\n';
                }
                else if (page->mTarget == "mwscript:BirthSign")
                {
                    const auto& signs = world.worldContent()->mScripts.mOptions.at("BirthSign");
                    const auto sign = signs.begin()->first;
                    world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 1, {}, { "missing sign" } });
                    if (!page || actor->mState.mAttributes.contains("BirthSign"))
                        throw std::runtime_error("Invalid birthsign accepted");
                    world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 1, {}, { sign } });
                    if (page || actor->mState.mAttributes.at("BirthSign") != LuaV2::Value(sign))
                        throw std::runtime_error("Birthsign selection was not applied");
                }
                else if (page->mTarget == "mwscript:Race")
                {
                    const auto guard = graph->find("172852");
                    if (!guard || stage != 1 || std::hypot(guard->mState.mPosition.mX + 8914,
                            guard->mState.mPosition.mY + 73093) > 108)
                        throw std::runtime_error("Dock guard did not walk to the gangplank");

                    const auto& parts = world.worldContent()->mScripts.mBodyParts;
                    LuaV2::InteractionChoice choice{ page->mRevision, 2, {}, { "dark elf", "Female", "", "" } };
                    for (const auto& [key, part] : parts)
                        if (part.mRace == "dark elf" && part.mFemale)
                            choice.mFields[part.mHair ? 3 : 2] = key;
                    if (choice.mFields[2].empty() || choice.mFields[3].empty())
                        throw std::runtime_error("Missing playable Dark Elf parts");
                    auto invalid = choice;
                    invalid.mFields[1] = "Male";
                    world.updateInteraction(id, invalid);
                    if (!player->mState.mInteraction || player->mState.mInteraction->mRevision != choice.mRevision)
                        throw std::runtime_error("Server accepted mismatched head and hair");
                    world.updateInteraction(id, readChoice(makeChoice(choice)));
                    if (!player->mState.mInteraction || player->mState.mInteraction->mTarget != "mwscript:Name")
                        throw std::runtime_error("Back did not restore the name prompt");
                    world.updateInteraction(id, LuaV2::InteractionChoice{ player->mState.mInteraction->mRevision, 1, "Prisoner" });
                    if (!player->mState.mInteraction || player->mState.mInteraction->mTarget != "mwscript:Race")
                        throw std::runtime_error("Name confirmation did not restore the race prompt");
                    choice.mRevision = player->mState.mInteraction->mRevision;
                    choice.mIndex = 1;
                    world.updateInteraction(id, readChoice(makeChoice(choice)));
                    const auto& values = actor->mState.mAttributes;
                    if (player->mState.mInteraction || values.at("Race") != LuaV2::Value(choice.mFields[0])
                        || values.at("Female") != LuaV2::Value(true) || values.at("Head") != LuaV2::Value(choice.mFields[2])
                        || values.at("Hair") != LuaV2::Value(choice.mFields[3]))
                        throw std::runtime_error("Appearance was not applied");
                    std::cout << "Validated race, sex, face, hair and Back navigation.\n";
                }
                else
                {
                    const std::string name = page->mTarget == "mwscript:Name" ? "Prisoner" : "";
                    world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 1, name });
                }
                answerAt = -1;
            }
        }
        if (travelStart < 0)
        {
            const auto guard = graph->find("397568");
            if (guard && guard->mState.mAttributes.contains("Package")
                && guard->mState.mAttributes.at("Package") == LuaV2::Value(std::string("Travel")))
            {
                if (tick < 198 || voiceCount != 1)
                    throw std::runtime_error("Guard timer ignored the name menu or interrupted Jiub");
                travelStart = tick;
                const auto navigation = graph->mNavigation(guard->mState.mParent, guard->mState.mBounds);
                const auto& shape = navigation->shape();
                std::cout << tick << " Guard started AITravel with radius " << shape.mRadius
                          << " and height " << shape.mHeight << ".\n";
            }
            if (tick > 204 && travelStart < 0)
                throw std::runtime_error("Guard timer paused during speech");
        }
        // Measure the cruising speed separately from the displacement through the initial turn.
        else if (tick >= travelStart + 9 && tick <= travelStart + 19)
        {
            const auto guard = graph->find("397568");
            if (!guard)
                throw std::runtime_error("Missing prison ship escort");
            const auto& pos = guard->mState.mPosition;
            if (tick > travelStart + 9)
            {
                const double speed = std::hypot(pos.mX - escortStart.mX, pos.mY - escortStart.mY) / 0.05;
                peakSpeed = std::max(peakSpeed, speed);
            }
            escortStart = pos;
            if (tick == travelStart + 19)
            {
                if (std::abs(peakSpeed - expectedSpeed) > 1)
                    throw std::runtime_error("Unexpected prison ship escort speed " + std::to_string(peakSpeed));
                std::cout << "Prison ship escort reached " << peakSpeed << " units per second.\n";
            }
        }

        const auto& flags = actor->mState.mAttributes;
        if (flags.at("PlayerControlsDisabled") == LuaV2::Value(true))
            continue;
        if (stage == 0 && flags.contains("Name"))
        {
            // Follow the guard's trail so the escort can wait for the player without
            // the test player blocking the route. Only the player gets repositioned.
            const auto guard = graph->find("397568");
            if (!guard)
                throw std::runtime_error("Missing prison ship escort");
            const auto walkSpeed = std::get<double>(guard->mState.mAttributes.at("WalkSpeed"));
            if (std::abs(walkSpeed - expectedSpeed) > 0.01)
                throw std::runtime_error("Unexpected guard walk speed " + std::to_string(walkSpeed));
            const auto& pos = guard->mState.mPosition;
            if (std::hypot(pos.mX - previous.mX, pos.mY - previous.mY) > 150)
            {
                if (!graph->mTravel(actor, { "Imperial Prison Ship", previous, 0, true }))
                    throw std::runtime_error("Cannot follow prison ship escort");
                previous = pos;
            }

            // CharGenWalkNPC issues a final AITravel after the escort up the stairs.
            if (pos.mZ < 90 || pos.mY > 220 || !guard->mPrivate.contains("GoalY")
                || guard->mPrivate.at("GoalY") != LuaV2::Value(174.0)
                || guard->mState.mAttributes.at("Package") != LuaV2::Value(std::string("Idle")))
                continue;

            // Approach the lantern from the aisle, clear of the table and the escort.
            const auto lantern = graph->find("474373");
            if (!lantern || !lantern->mState.mStack
                || !graph->mTravel(actor, { "Imperial Prison Ship", { -43, -97, 109 }, 0, true })
                || !world.inventory().mInReach(actor->mState, lantern->mState, {}))
                throw std::runtime_error("Could not reach the prison ship lantern");
            if (graph->mExecuteInventory(actor->mState.mId, { LuaV2::InventoryAction::Pickup, lantern->mState.mId,
                    {}, {}, 1, lantern->mState.mRevision }, false)
                || lantern->mState.mParent != actor->mState.mParent)
                throw std::runtime_error("Took the prison ship lantern before inventory was enabled");
            std::cout << "Blocked a reachable prison ship lantern before inventory unlock.\n";

            const auto hatch = graph->find("397569");
            const auto record = hatch ? graph->find(hatch->mState.mRecord) : nullptr;
            if (!record || hatch->mState.mKind != LuaV2::Kind::Door
                || std::get<std::string>(record->mState.mAttributes.at("OpenSoundId")).empty())
                throw std::runtime_error("Missing hatch sound record");
            const auto listener = graph->observe();
            if (hatch->mState.mAttributes.at("Teleport") != LuaV2::Value(true)
                || !graph->mTravel(actor, { "Imperial Prison Ship", { 78, 150, 180 }, 0, true }))
                throw std::runtime_error("Could not approach the hatch");
            for (unsigned step = 1; step < 50 && actor->mState.mParent == "cell:Imperial Prison Ship"; ++step)
            {
                world.stepPlayer(id, MovementIntent{ step, { .mForward = -1 } }, runtime.movement(), 0.05);
                runtime.step(0.05);
                if (const auto& page = player->mState.mInteraction)
                    world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 1 });
                const auto& feet = actor->mState.mPosition;
                const auto& pivot = hatch->mState.mPosition;
                const auto distance = std::hypot(feet.mX - pivot.mX, feet.mY - pivot.mY, feet.mZ - pivot.mZ);
                const auto& cast = graph->castFor(actor->mState.mParent);
                const Physics::BodyFilter onlyHatch = [&](std::uint32_t body) { return body == hatch->mState.mNetworkId; };
                const Physics::Point eyes{ feet.mX, feet.mY, feet.mZ + actor->mState.mBounds.mHeight };
                const Physics::Point aim{ pivot.mX, pivot.mY + 32, pivot.mZ + 32 };
                const auto surface = cast({ eyes, aim, 0, 0, false, false, &onlyHatch });
                const auto visible = cast({ eyes, aim });
                if (!surface || !visible || visible->mPosition != surface->mPosition)
                    continue;
                const auto& hit = surface->mPosition;
                if (std::hypot(hit.mX - eyes.mX, hit.mY - eyes.mY, hit.mZ - eyes.mZ) > 192)
                    continue;
                LuaV2::ActivationFailure failure{};
                if (world.activate(id, { hatch->mState.mNetworkId, hatch->mState.mRevision, 1, { step, hit } },
                        runtime.activation(), {}, &failure) != LuaV2::ActivationDecision::Standard)
                    throw std::runtime_error("First hatch activation rejected: " + std::string(LuaV2::failureName(failure)));
                // Vanilla iMaxActivateDist is 192. The hatch surface is already in reach from the stairs.
                if (distance <= 192)
                    throw std::runtime_error("Hatch activation waited until the pivot was in reach of the feet");
                if (listener->mActivations.empty() || listener->mActivations.back().mAction != "Travel"
                    || listener->mActivations.back().mRecord != record->mState.mId
                    || listener->mActivations.back().mPosition != pivot)
                    throw std::runtime_error("Missing hatch activation at the source position");
                std::cout << "Hatch pivot distance " << distance << '\n';
            }
            const auto deckGuard = graph->find("172848");
            if (actor->mState.mParent != "cell:Esm3ExteriorCell:-2:-9" || !deckGuard
                || deckGuard->mState.mParent != actor->mState.mParent)
                throw std::runtime_error("Hatch did not load the deck guard in the destination");
            const auto initialHeight = deckGuard->mState.mPosition.mZ;
            for (int frame = 0; frame < 20 && !deckGuard->mState.mGrounded; ++frame)
                runtime.step(0.05);
            std::cout << "Deck guard Z " << initialHeight << " -> " << deckGuard->mState.mPosition.mZ << '\n';
            if (!deckGuard->mState.mGrounded)
                throw std::runtime_error("Idle deck guard did not settle on the ship");
            std::cout << "Escorted to the upper deck and loaded the exterior guard through the hatch.\n";
            checkGangplankRails(true);
            // Approach from the deck and walk the full slope using ordinary player movement.
            constexpr float downhill = -1.033f;
            if (!graph->mTravel(actor, { "Esm3ExteriorCell:-2:-9", { -8487, -73357, 190 }, downhill, true }))
                throw std::runtime_error("Could not approach the gangplank");
            const auto& feet = actor->mState.mPosition;
            for (unsigned step = 50; step < 50 + 6 * physicsHz && feet.mX > -8880; ++step)
            {
                world.stepPlayer(id, MovementIntent{ step, { .mForward = 1, .mYaw = downhill, .mHasFacing = true } },
                    runtime.movement(), movementSeconds);
                runtime.step(movementSeconds);
            }
            if (feet.mX > -8880 || std::abs(feet.mY + 73122) > 20 || std::abs(feet.mZ - 92) > 3)
                throw std::runtime_error("Could not walk from the deck down the gangplank to the dock");
            std::cout << "Walked down the gangplank to the dock.\n";
            ++stage;
        }
        else if (stage == 1 && flags.contains("Race"))
        {
            const auto guard = graph->find("172852");
            if (!guard)
                throw std::runtime_error("Missing dock guard after race selection");
            const auto& pos = guard->mState.mPosition;
            if (std::hypot(pos.mX + 9944, pos.mY + 72481) > 32)
                continue;
            std::cout << "Dock guard walked to the gangplank and returned to the Census Office.\n";
            // Stand on the floor next to Socucius, inside his 100-unit greeting trigger.
            if (!graph->mTravel(actor, { "Seyda Neen, Census and Excise Office", { 180, -111, 193 }, 0, true }))
                throw std::runtime_error("Cannot approach Socucius");
            ++stage;
        }
        else if (stage == 2 && flags.contains("Class") && flags.contains("BirthSign"))
        {
            for (const auto& [key, object] : graph->objects())
                if (object->mState.mRecord == "record:chargen statssheet" && object->mState.mStack
                    && object->mState.mParent == actor->mState.mParent
                    && object->mState.mAttributes.contains("Disabled")
                    && object->mState.mAttributes.at("Disabled") == LuaV2::Value(false))
                {
                    if (!graph->mTravel(actor, { "Seyda Neen, Census and Excise Office", { 180, -111, 193 }, 0, true }))
                        throw std::runtime_error("Cannot approach the papers");
                    if (flags.at("InventoryMenuEnabled") != LuaV2::Value(false))
                        throw std::runtime_error("Inventory was already enabled before activating the papers");
                    const LuaV2::InventoryRequest pickup{ LuaV2::InventoryAction::Pickup, key, {}, {}, 1,
                        object->mState.mRevision };
                    const auto& page = player->mState.mInteraction;
                    if (!graph->mExecuteInventory(actor->mState.mId, pickup, false)
                        || flags.at("InventoryMenuEnabled") != LuaV2::Value(true) || !page
                        || page->mTarget != key || page->mOptions.size() != 1
                        || object->mState.mParent != actor->mState.mParent)
                        throw std::runtime_error("Reading the papers should enable inventory without taking them");
                    if (!player->mState.mSpeech)
                        throw std::runtime_error("Expected to open the papers during speech");
                    world.finishSpeech(id, player->mState.mSpeech->mRevision - 1);
                    if (!page || !player->mState.mSpeech)
                        throw std::runtime_error("Stale speech completion affected a new line or the reader");
                    world.finishSpeech(id, player->mState.mSpeech->mRevision);
                    if (!page || player->mState.mSpeech)
                        throw std::runtime_error("Speech completion must leave the reader open");
                    if (graph->mExecuteInventory(actor->mState.mId, pickup, false))
                        throw std::runtime_error("A second pickup was allowed through a blocking reader");
                    const auto first = page->mRevision;
                    world.updateInteraction(id, LuaV2::InteractionChoice{ first, 0 });
                    if (page || object->mState.mParent != actor->mState.mParent
                        || !graph->mExecuteInventory(actor->mState.mId, pickup, false) || !page)
                        throw std::runtime_error("Closed papers could not be read again");
                    world.updateInteraction(id, LuaV2::InteractionChoice{ first, 1 });
                    if (!page || page->mTarget != key || object->mState.mParent != actor->mState.mParent)
                        throw std::runtime_error("Stale Take choice acquired the papers");
                    world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, 1 });
                    if (object->mState.mParent != "inventory:" + actor->mState.mId)
                        throw std::runtime_error("Take did not transfer the release papers");
                    std::cout << "Opened, closed and took the release papers.\n";

                    ++stage;
                    break;
                }
        }
        else if (stage == 3 && !player->mState.mInteraction && flags.contains("InventoryMenuEnabled"))
        {
            const auto door = graph->find("172860");
            if (!door || door->mState.mRecord != "record:chargen door hall")
                throw std::runtime_error("Missing Census Office hall door");
            const auto& attributes = door->mState.mAttributes;
            if (!approachedDoorGuard)
            {
                verifyGroundPlacement(world, actor);
                verifyBookshelf(world, actor, player);
                if (attributes.at("Locked") != LuaV2::Value(true) || attributes.at("LockLevel") != LuaV2::Value(100.0))
                    throw std::runtime_error("Expected a level 100 lock before approaching the guard");
                if (!graph->mTravel(actor, { "Seyda Neen, Census and Excise Office", { 126, 140, 211 }, 0, true }))
                    throw std::runtime_error("Cannot approach the Census Office guard");
                approachedDoorGuard = true;
                continue;
            }
            if (attributes.at("Locked") != LuaV2::Value(false))
                continue;
            if (attributes.at("LockLevel") != LuaV2::Value(-100.0))
                throw std::runtime_error("Unlocked hall door did not retain its TES3 lock level");
            const auto sounds = std::ranges::count_if(graph->mReplication.mOutgoing, [&](const auto& event) {
                const auto& args = event.mArguments;
                return event.mName == "Numidium.Sound3D" && args.size() == 4
                    && std::get<LuaV2::EventObject>(args[0]).mId == door->mState.mId
                    && Misc::StringUtils::ciEqual(std::get<std::string>(args[1]), "Open Lock")
                    && std::get<double>(args[2]) == 1 && std::get<double>(args[3]) == 1;
            });
            if (sounds != 1 || flags.at("PlayerFightingDisabled") != LuaV2::Value(false))
                throw std::runtime_error("Guard did not play Open Lock once and finish his script");
            std::cout << "Guard unlocked the Census Office hall door and played Open Lock at the door.\n";
            const auto& cast = graph->castFor(door->mState.mParent);
            verifyPillarJump(cast);
            // Probe the actual NIF on both sides of its hinge, excluding the surrounding walls.
            const Physics::BodyFilter onlyHallDoor = [&](std::uint32_t body) {
                return body == door->mState.mNetworkId;
            };
            const auto [x, y, z] = door->mState.mPosition;
            const auto probe = [&] {
                unsigned hits = 0;
                for (float offset : { -40.f, 40.f })
                {
                    hits = 2 * hits + cast({ { x + offset, y - 50, z + 60 }, { x + offset, y + 50, z + 60 },
                        5, 0, false, false, &onlyHallDoor }).has_value();
                    hits = 2 * hits + cast({ { x - 50, y + offset, z + 60 }, { x + 50, y + offset, z + 60 },
                        5, 0, false, false, &onlyHallDoor }).has_value();
                }
                return hits;
            };
            if (!player->mState.mSpeech)
                throw std::runtime_error("Expected to activate the hall door during the guard's line");
            const auto closed = probe();
            const auto request = makeActivation({ door->mState.mNetworkId, door->mState.mRevision, 1,
                { account->mActor.mMovementSequence, Physics::Point{ x, y, z + 60 } } });
            const auto decoded = readActivation(request);
            LuaV2::ActivationFailure reason{};
            if (!decoded || !decoded->mFocus.mHit
                || world.activate(id, *decoded, runtime.activation(), {}, &reason) != LuaV2::ActivationDecision::Standard)
                throw std::runtime_error("First hall door activation failed: " + std::string(LuaV2::failureName(reason)));
            for (int step = 0; step < 20; ++step)
                world.stepKinematics(0.05);
            const auto opened = probe();
            if (door->mState.mMotion || !(closed & ~opened) || !(opened & ~closed))
                throw std::runtime_error("Census Office door collision did not swing out of the doorway");
            std::cout << "Census Office door cleared its old collision and blocked at the open angle.\n";
            verifyDaggerTutorial(world, runtime, id, player, actor);
            verifyPlatterTheft(world, runtime, id, player, actor);

            // The captain can leave his starting position in response to the theft.
            const auto captain = graph->find("172858");
            if (!captain || captain->mState.mRecord != "record:chargen captain")
                throw std::runtime_error("Missing Census Office captain");
            auto approach = captain->mState.mPosition;
            approach.mX -= 54;

            // The first exit into the courtyard faces 315 degrees. The arrival frame
            // echoes the replicated rotation straight into the next movement packet.
            const auto exit = graph->find("119665");
            if (!exit || exit->mState.mRecord != "record:chargen door exit"
                || !graph->mTravel(actor, { "Seyda Neen, Census and Excise Office", { 800, 850, 190 } }))
                throw std::runtime_error("Cannot approach the Census Office courtyard exit");
            if (world.activate(id, { exit->mState.mNetworkId, exit->mState.mRevision, 2 }, runtime.activation(), {}, &reason)
                    != LuaV2::ActivationDecision::Standard
                || actor->mState.mParent != "cell:Esm3ExteriorCell:-2:-9")
                throw std::runtime_error("Cannot exit into the courtyard: " + std::string(LuaV2::failureName(reason)));
            const auto& rotation = actor->mState.mRotation;
            const auto arrival = readMovement(makeMovement({ account->mActor.mMovementSequence + 1,
                { .mYaw = rotation.mZ, .mPitch = rotation.mX }, actor->mState.mTravelSequence }));
            if (!arrival || std::abs(arrival->mInput.mYaw + std::numbers::pi_v<float> / 4) > 0.00001f)
                throw std::runtime_error("Wrong facing after leaving the Census Office");
            std::cout << "First courtyard movement packet preserved the Census Office exit heading.\n";
            travel("Seyda Neen, Census and Excise Office", approach);
            const auto firstVoice = graph->mReplication.mOutgoing.size();
            for (int tick = 0; tick < 14; ++tick)
                runtime.step(0.05);
            const auto& events = graph->mReplication.mOutgoing;
            if (std::none_of(events.begin() + firstVoice, events.end(), [&](const auto& event) {
                    return event.mName == "Numidium.Voice" && event.mArguments.size() >= 3
                        && std::get<LuaV2::EventObject>(event.mArguments[0]).mId == captain->mState.mId
                        && !std::get<std::string>(event.mArguments[1]).empty()
                        && !std::get<std::string>(event.mArguments[2]).empty();
                }))
                throw std::runtime_error("Missing ambient voiced greeting from Sellus Gravius");
            std::cout << "Sellus Gravius spoke a proximity greeting before activation.\n";
        }
        else if (stage == 4 && !player->mState.mInteraction)
        {
            for (const auto& [key, object] : graph->objects())
                if (object->mState.mKind == LuaV2::Kind::NPC && object->mState.mRecord == "record:chargen captain")
                {
                    LuaV2::ActivationFailure failure{};
                    world.activate(id, { object->mState.mNetworkId, object->mState.mRevision, 1 },
                        runtime.activation(), {}, &failure);
                    const auto& page = player->mState.mInteraction;
                    if (!page)
                        throw std::runtime_error(
                            "Captain did not greet the player: " + std::string(LuaV2::failureName(failure)));
                    const auto select = [&](std::string_view name) {
                        const auto& current = player->mState.mInteraction;
                        if (!current)
                            throw std::runtime_error("Captain ended the dialogue unexpectedly");
                        auto option = std::ranges::find(current->mOptions, name);
                        if (option == current->mOptions.end())
                            throw std::runtime_error("Missing " + std::string(name) + " after " + current->mText);
                        world.updateInteraction(id, LuaV2::InteractionChoice{ current->mRevision,
                            static_cast<std::uint8_t>(option - current->mOptions.begin() + 1) });
                    };
                    select("Morrowind");
                    select("duties");
                    select("Background");
                    if (!page || page->mText.find("Knight Errant of the Imperial Legion") == std::string::npos)
                        throw std::runtime_error("Missing captain rank: " + (page ? page->mText : "no response"));
                    select("Balmora");
                    if (!page || !page->mText.starts_with("Balmora is north"))
                        throw std::runtime_error("Missing Balmora directions: " + (page ? page->mText : "no response"));
                    const auto& markers = actor->mMechanics.at("MWMapMarkers");
                    const auto countMarkers = [&] {
                        return std::ranges::count_if(graph->mReplication.mOutgoing, [&](const auto& event) {
                            return event.mName == "Numidium.MapMarkers" && event.mPlayer == player->mState.mId;
                        });
                    };
                    if (markers.size() != 7 || countMarkers() != 3)
                        throw std::runtime_error("Missing Sellus map markers");
                    select("Balmora");
                    if (countMarkers() != 3)
                        throw std::runtime_error("Repeated directions duplicated map markers");

                    // A late world UI receives the existing markers in one private batch.
                    graph->deliver({ "Numidium.MapMarkers", {}, player->mState.mId });
                    runtime.dispatchWorldEvents();
                    if (countMarkers() != 4)
                        throw std::runtime_error("Missing map marker replay");
                    const auto& batch = std::get<std::string>(graph->mReplication.mOutgoing.back().mArguments.at(0));
                    for (const auto& [cell, known] : markers)
                        if (batch.find(cell + "\n") == std::string::npos)
                            throw std::runtime_error("Missing restored marker for " + cell);
                    std::cout << "Sellus rank, Balmora directions and private map markers verified\n";
                    for (const auto& [itemId, item] : graph->objects())
                        if (item->mState.mRecord == "record:bk_a1_1_caiuspackage"
                            && item->mState.mParent == "inventory:" + actor->mState.mId)
                        {
                            if (actor->mMechanics.at("MWJournal").at("a1_1_findspymaster") != LuaV2::Value(1.0))
                                throw std::runtime_error("Expected first journal entry");
                            world.updateInteraction(id, LuaV2::InteractionChoice{ player->mState.mInteraction->mRevision, 0 });
                            travel("Seyda Neen, Census and Excise Office", { 1184, -672, 206 });
                            break;
                        }
                    if (stage != 5)
                        throw std::runtime_error("Captain did not issue the package");
                    break;
                }
        }
        else if (stage == 5 && !player->mState.mInteraction)
        {
            for (const auto& [key, door] : graph->objects())
            {
                const auto& state = door->mState;
                if (state.mRecord != "record:chargen exit door" || state.mParent != actor->mState.mParent)
                    continue;
                const auto start = actor->mState.mParent;
                world.activate(id, { state.mNetworkId, state.mRevision, 2 }, runtime.activation());
                if (start == actor->mState.mParent || actor->mMechanics.at("MWScript").at("var/chargenstate") != LuaV2::Value(-1.0))
                    throw std::runtime_error("Failed to leave Census Office");
                for (const auto* menu : { "InventoryMenuEnabled", "MagicMenuEnabled", "StatsMenuEnabled", "MapMenuEnabled" })
                    if (actor->mState.mAttributes.at(menu) != LuaV2::Value(true))
                        throw std::runtime_error(std::string("Missing menu unlock for ") + menu);
                runtime.step(0.05);
                checkGangplankRails(false);
                LuaV2::Destination placement;
                const auto evidenceChest = graph->mMarkerContainer(actor, "prisonmarker", "stolen_goods", placement);
                if (!evidenceChest || evidenceChest->mState.mParent != "cell:Seyda Neen, Census and Excise Office"
                    || placement.mCell != "Esm3ExteriorCell:-2:-9")
                    throw std::runtime_error("Could not find the prison evidence chest for Seyda Neen");
                std::cout << "Released into " << actor->mState.mParent << "\n";

                // The map tutorial must be dismissed before activating another door.
                if (const auto& tutorial = player->mState.mInteraction)
                {
                    if (tutorial->mTarget != "mwscript:Message" || tutorial->mOptions.size() != 1)
                        throw std::runtime_error("Unexpected prompt on release: " + tutorial->mTarget);
                    world.updateInteraction(id, LuaV2::InteractionChoice{ tutorial->mRevision, 1 });
                }

                // Approach the captain's door from the courtyard. Starting the spawn search
                // one ring away from the destination marker puts the player on a table.
                LuaV2::ActivationFailure reason{};
                const auto entry = graph->find("113833");
                if (!entry || !graph->mTravel(actor, { "Esm3ExteriorCell:-2:-9", { -10190, -71556, 153 }, -2.35f, true }))
                    throw std::runtime_error("Cannot approach the captain's door");
                if (world.activate(id, { entry->mState.mNetworkId, entry->mState.mRevision, 3 }, runtime.activation(), {}, &reason)
                        != LuaV2::ActivationDecision::Standard
                    || actor->mState.mParent != "cell:Seyda Neen, Census and Excise Office")
                    throw std::runtime_error("Cannot enter the captain's office: " + std::string(LuaV2::failureName(reason)));
                const auto& landing = actor->mState.mPosition;
                if (landing.mX != 1175 || landing.mY != -611 || landing.mZ != 193)
                    throw std::runtime_error("Unexpected office landing " + std::to_string(landing.mX) + ", "
                        + std::to_string(landing.mY) + ", " + std::to_string(landing.mZ));
                std::cout << "Captain's door landed on the floor at the authored marker.\n";

                travel("Seyda Neen, Census and Excise Office", { 126, 140, 211 });
                runtime.step(0.05);
                const auto emptyPurse = [&] {
                    for (const auto& [key, item] : graph->objects())
                    {
                        const auto& state = item->mState;
                        if (state.mParent != "inventory:" + actor->mState.mId || state.mRecord != "record:gold_001")
                            continue;
                        if (!world.inventory().execute(actor->mState.mId,
                                { LuaV2::InventoryAction::Destroy, key, {}, {}, state.mStack->mCount, state.mRevision }, true))
                            throw std::runtime_error("Could not remove test gold");
                        break;
                    }
                };
                const auto fundFine = [&] {
                    if (!world.inventory().execute(actor->mState.mId,
                            { LuaV2::InventoryAction::Create, "record:gold_001", {}, {}, 100 }, true))
                        throw std::runtime_error("Could not set up test fine");
                };
                emptyPurse();
                const auto arrest = stealBread("test:fine");
                const auto broke = graph->mInteract(actor, arrest, -1);
                if (!broke || broke->mOptions.size() != 2 || broke->mOptions[0].find("Jail") == std::string::npos
                    || broke->mOptions[1].find("Resist") == std::string::npos)
                    throw std::runtime_error("Unexpected guard choices without gold: " + (broke ? broke->mText : "none"));
                fundFine();
                const auto offer = graph->mInteract(actor, arrest, -1);
                if (!offer || offer->mText == broke->mText || offer->mOptions.size() != 3
                    || offer->mOptions[0].find("Pay") == std::string::npos)
                    throw std::runtime_error("Missing payment choices: " + (offer ? offer->mText : "none"));
                emptyPurse();
                const auto expired = graph->mInteract(actor, arrest, 1);
                if (!expired || expired->mOptions != broke->mOptions || actor->mState.mAttributes.at("Bounty") == LuaV2::Value(0.))
                    throw std::runtime_error("Guard accepted an unaffordable fine");
                fundFine();
                if (!graph->mInteract(actor, arrest, -1))
                    throw std::runtime_error("Could not resume arrest");
                const auto receipt = graph->mInteract(actor, arrest, 1);
                if (!receipt || actor->mState.mAttributes.at("Bounty") != LuaV2::Value(0.)
                    || actor->mMechanics.contains("Stolen/ingred_bread_01"))
                    throw std::runtime_error("Fine payment failed: " + (receipt ? receipt->mText : "none"));
                const auto jail = stealBread("test:jail");
                const auto sentence = graph->mInteract(actor, jail, -1);
                if (!sentence || sentence->mOptions.size() != 3)
                    throw std::runtime_error("Missing jail choice");
                // Seyda Neen's prison marker points back into this same interior.
                const auto before = actor->mState.mTravelSequence;
                const auto elapsed = graph->find("simulation")->mState.mAttributes.at("Elapsed");
                const auto result = graph->mInteract(actor, jail, 2);
                if (!result || result->mOptions != std::vector<std::string>{ "Goodbye" }
                    || actor->mState.mTravelSequence != before || graph->find("simulation")->mState.mAttributes.at("Elapsed") != elapsed
                    || actor->mState.mAttributes.at("Bounty") != LuaV2::Value(0.)
                    || actor->mMechanics.contains("Stolen/ingred_bread_01"))
                    throw std::runtime_error("Jail did not wait for the guard's final Goodbye");
                auto closing = player->mState;
                closing.mInteraction = result;
                closing.mInteraction->mTarget = jail->mState.mId;
                graph->put(std::move(closing));
                world.updateInteraction(id, LuaV2::InteractionChoice{ result->mRevision, 1 });
                runtime.dispatchWorldEvents();
                if (actor->mState.mTravelSequence == before || graph->find("simulation")->mState.mAttributes.at("Elapsed") == elapsed
                    || actor->mState.mAttributes.at("Bounty") != LuaV2::Value(0.)
                    || actor->mMechanics.contains("Stolen/ingred_bread_01"))
                    throw std::runtime_error("Jail sentence failed: " + (result ? result->mText : "none"));
                const auto release = graph->mMarkerPlacement("Esm3ExteriorCell:-2:-9", "prisonmarker");
                const auto& feet = actor->mState.mPosition;
                if (!release || actor->mState.mParent != "cell:" + release->mCell
                    || std::hypot(feet.mX - release->mPosition.mX, feet.mY - release->mPosition.mY) > 1)
                    throw std::runtime_error("Jail did not release the player at the exterior prison marker");
                std::cout << "Guard dialogue accepted a fine and later sent the player to " << actor->mState.mParent << "\n";

                auto sourceDb = Sqlite3::makeDb(":memory:", "PRAGMA foreign_keys=ON;");
                Persistence::Store source(*sourceDb);
                source.createSchema();
                source.registerNamespace({ { Persistence::Domain::Game, "inventory" }, 1 });
                source.registerNamespace({ { Persistence::Domain::Game, "simulation" }, 1 });
                writeInventories(source, world);
                writeSimulation(source, world);
                if (!actor->mMechanics.contains("StartingMagic"))
                    throw std::runtime_error("Starting magic was not initialized after character generation");
                const auto saved = source.read({ { Persistence::Domain::Game, "simulation" }, 1 },
                    { Persistence::Scope::Character, account->mCharacter.toString(), "mechanics" });
                if (!saved || !std::get<Persistence::Value::Map>(saved->mData).contains("MWProfile"))
                    throw std::runtime_error("Missing generated character in its world");
                std::cout << "Saved the generated Morrowind character in its own world.\n";

                travel("Seyda Neen, Census and Excise Office", { 126, 140, 211 });
                runtime.step(0.05);
                const auto guard = graph->find("172857");
                const auto disposition = [&](LuaV2::Stance stance) {
                    const auto sequence = world.players().at(id).mActor.mMovementSequence + 1;
                    world.stepPlayer(id, MovementIntent{ sequence, { .mStance = stance } }, runtime.movement(), 0.05);
                    const auto greeting = graph->mInteract(actor, guard, -1);
                    if (!greeting)
                        throw std::runtime_error("Census Office guard failed to greet the player");
                    return std::get<double>(greeting->mData.at("Disposition"));
                };
                const double relaxed = disposition(LuaV2::Stance::Relaxed);
                if (disposition(LuaV2::Stance::Weapon) != relaxed - 5 || disposition(LuaV2::Stance::Relaxed) != relaxed)
                    throw std::runtime_error("Census Office guard did not apply and remove the drawn weapon penalty");
                std::cout << "Guard disposition " << relaxed << " dropped by 5 while the weapon was drawn.\n";

                // Exercise the ESM arrest greeting after chargen, including its MWScript result.
                actor->mMechanics["MWTopics"]["background"] = true;
                graph->setAttribute(graph->find("inventory:" + actor->mState.mId),
                    "Disposition:" + guard->mState.mId, 15., false);
                const auto& position = actor->mState.mPosition;
                actor->mState.mRotation.mZ = std::atan2(guard->mState.mPosition.mX - position.mX,
                    guard->mState.mPosition.mY - position.mY);
                graph->mCombatInputs.emplace_back(actor, LuaV2::CombatRequest{ 1, LuaV2::CombatAction::Attack, {} });
                for (int step = 0; step < 40 && !guard->mPrivate.contains("Pursuing"); ++step)
                    runtime.step(0.05);
                if (!guard->mPrivate.contains("Pursuing") || guard->mState.mAttributes.contains("CombatTarget")
                    || actor->mState.mAttributes.at("Bounty") != LuaV2::Value(40.))
                    throw std::runtime_error("Census Office guard did not pursue after an assault");
                world.updateInteraction(id, {});
                const auto& warning = player->mState.mInteraction;
                if (!warning || warning->mTarget != guard->mState.mId || warning->mOptions.size() != 3
                    || warning->mOptions[2].find("Resist") == std::string::npos)
                    throw std::runtime_error("Missing arrest dialogue after assault: " + (warning ? warning->mText : "none"));
                // Background requires 30 disposition. Info Refusal keeps it on the
                // sidebar at low disposition, separate from the three valid choices.
                bool hasBackground = false;
                for (const auto& [field, value] : warning->mData)
                    if (field.starts_with("Sidebar") && value == LuaV2::Value(std::string("Background")))
                        hasBackground = true;
                if (std::get<double>(warning->mData.at("Disposition")) >= 30)
                    throw std::runtime_error("Expected a low-disposition arrest");
                if (!hasBackground || warning->canClose())
                    throw std::runtime_error("Missing locked Background topic during arrest");
                world.updateInteraction(id, LuaV2::InteractionChoice{ warning->mRevision, 3 });
                if (guard->mPrivate.contains("Pursuing") || !guard->mState.mAttributes.contains("CombatTarget"))
                    throw std::runtime_error("Census Office guard failed to fight after resisting arrest");
                if (!warning || warning->mText.empty() || warning->mOptions.size() != 1
                    || warning->mOptions.front() != "Goodbye" || !warning->canClose()
                    || warning->mData.at("Finished") != LuaV2::Value(true))
                    throw std::runtime_error("Resist Arrest discarded the guard's closing response");
                const auto goodbyeRevision = warning->mRevision;
                world.updateInteraction(id, {});
                if (!warning || warning->mRevision != goodbyeRevision)
                    throw std::runtime_error("Combat dismissed Goodbye before the player answered");
                world.updateInteraction(id, LuaV2::InteractionChoice{ goodbyeRevision, 1 });
                if (warning || graph->mCanInteract(actor, guard) || !guard->mState.mAttributes.contains("CombatTarget"))
                    throw std::runtime_error("Goodbye did not end the conversation with the hostile guard");
                std::cout << "Census Office guard kept the arrest response open until Goodbye and remained hostile.\n";
                return;
            }
        }
    }
    throw std::runtime_error("Character generation stalled at " + actor->mState.mParent);
}

int main(int argc, char** argv)
{
    try
    {
        if (argc == 3 && std::string_view(argv[1]) == "--animation-attachments")
        {
            verifyAnimationAttachments(argv[2]);
            return 0;
        }
        if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "--gameplay-contacts")
        {
            verifyGameplayContacts(argc == 3 ? argv[2] : nullptr);
            return 0;
        }
        if (argc == 3 && std::string_view(argv[1]) == "--chargen")
        {
            verifyIntroduction(argv[2], false);
            verifyIntroduction(argv[2], true);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[1]) == "--join")
        {
            const auto config = Network::Content::readConfig(argv[3]);
            Network::Session session(config.mContent, argv[4]);
            std::string invite;
            if (!std::getline(std::cin, invite) || invite.empty())
                throw std::invalid_argument("Provide a server invite on stdin");
            session.join(argv[2], config.mPort, false, std::move(invite));
            const auto deadline = Clock::now() + std::chrono::seconds(30);
            while (Clock::now() < deadline)
            {
                if (const auto event = session.poll())
                {
                    if (event->mType != Network::Session::Event::Type::Connected)
                        throw std::runtime_error("Join failed: " + event->mReason);
                    if (session.isHosting() || session.inviteCode() || !session.assignment())
                        throw std::runtime_error("Invalid guest session");
                    std::cout << "Joined as " << session.assignment()->mCharacter.toString() << std::endl;
                    session.disconnect();
                    session.poll();
                    return 0;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            throw std::runtime_error("Timed out joining the server");
        }
        if (argc == 2 && std::string_view(argv[1]) == "--combat")
        {
            verifyCombatRules();
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--physics-interactions")
        {
            verifyPhysicsInteractions();
            return 0;
        }
        if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "--physics-terrain")
        {
            verifyTerrainParity(argc == 3 ? argv[2] : nullptr);
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--physics-parity")
        {
            verifyPhysicsParity(true);
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--physics")
        {
            verifyPhysics();
            return 0;
        }
        if (argc == 3 && std::string_view(argv[1]) == "--dialogue")
        {
            verifyDialogue(Network::Content::readConfig(argv[2]));
            return 0;
        }
        if (argc == 3 && std::string_view(argv[1]) == "--travel")
        {
            verifyTravel(Network::Content::readConfig(argv[2]));
            return 0;
        }
        if (argc == 3 && std::string_view(argv[1]) == "--physics")
        {
            verifyInterior(Network::Content::readConfig(argv[2]));
            return 0;
        }
        std::optional<Network::WorldSession> world;
        std::uint16_t port = 0;
        bool verifyManifest = false;
        if (argc == 2 && std::string_view(argv[1]) == "--world")
        {
            constexpr std::string_view cell = "Network Test Interior";
            const std::filesystem::path base = "content-match-base";
            const std::filesystem::path overlay = "content-match-overlay";
            std::filesystem::create_directories(base);
            std::filesystem::create_directories(overlay);
            writeWorldFixture(base / "world.esm", cell);
            writePlugin(base / "patch.esp", "Door override", base / "world.esm");
            writePlugin(base / "extra.esp", "Original");
            writePlugin(overlay / "extra.esp", "Modified plugin");
            constexpr std::string_view ordered = "content=world.esm\ncontent=patch.esp\ncontent=extra.esp\n";
            writeConfig("server-content.cfg", ordered);
            writeConfig("server-changed.cfg", ordered, true);
            writeConfig("server-reduced.cfg", "content=world.esm\ncontent=patch.esp\n");
            writeConfig("server-reordered.cfg", "content=world.esm\ncontent=extra.esp\ncontent=patch.esp\n");
            const auto config = Network::Content::readConfig("server-content.cfg");
            verifyPrivateMovement();
            verifyStreaming(config);
            verifyExteriorReplication(config, false);
            verifyExteriorReplication(config, true);
            world = Network::Content::loadWorld(config);
            if (world->door().mId != 0x01000009)
                throw std::runtime_error("Expected the addon's local door after its master-door override");
            verifyIdentityStorage(*world);
            verifyCharacterLimits(*world);
            verifyCharacterSelection(config);
            const auto saved = verifyWorldPersistence(config);
            verifyWorldCopy(config);
            verifyRemoteAccess(config);
            verifyEmbeddedSession(config, saved);
            verifyObjectMessages();
            verifyInventory(config);
            verifyAnalogMovement();
            verifyActivationValidation();
            verifyMultiplayerScripts(config);
            port = config.mPort;
            verifyManifest = true;
        }
        else if (argc == 1)
        {
            port = 25566;
        }
        else if (argc == 2 || argc == 4)
        {
            const std::string_view input(argv[1]);
            const auto [end, error] = std::from_chars(input.data(), input.data() + input.size(), port);
            if (error != std::errc{} || end != input.data() + input.size() || port == 0)
                throw std::invalid_argument("Expected the port of a running numidium-server");
            if (argc == 4)
            {
                const auto config = std::string_view(argv[2]) == "--config"
                    ? Network::Content::readConfig(argv[3])
                    : Network::Content::Config{ { argv[2] }, argv[3] };
                world = Network::Content::loadWorld(config);
            }
        }
        else
            throw std::invalid_argument("Usage: numidium-server-test [--world | --join IP CONFIG PROFILE | --physics [CONFIG] | --physics-parity | --physics-terrain [CONFIG] | --physics-interactions | --travel CONFIG | --dialogue CONFIG | PORT [--config FILE | FILE CELL]]");

        Network::Transport transport;
        std::optional<Network::Server> server;
        if (argc == 1 || verifyManifest)
            server.emplace(transport, port, world);

        const auto fingerprint = world ? world->fingerprint() : Network::ContentFingerprint{};
        const auto firstAccount = Network::AccountId::generate();
        Client first(transport, port, Network::makeHello(fingerprint, firstAccount));
        Client second(transport, port, Network::makeHello(fingerprint, Network::AccountId::generate()));
        auto wrongVersion = Network::makeHello(fingerprint, Network::AccountId::generate());
        wrongVersion[5] ^= 1;
        Client incompatible(transport, port, wrongVersion);
        waitFor(transport, server, [&] { return admitted(first) && admitted(second); }, "Expected two welcomes");
        waitFor(
            transport, server, [&] { return closedWithReason(incompatible, "Expected a compatible Project Numidium hello"); },
            "Expected protocol-version rejection");
        std::cout << "Two clients joined and the incompatible client was rejected.\n";
        if (verifyManifest)
        {
            const auto changed = Network::Content::readConfig("server-changed.cfg");
            const auto reordered = Network::Content::readConfig("server-reordered.cfg");
            verifyRejected(transport, server, port, Network::Content::fingerprint(changed.mContent));
            verifyRejected(transport, server, port, Network::Content::fingerprint(reordered.mContent));
            std::cout << "Rejected modified plugin bytes and reordered plugins.\n";
        }
        if (world)
        {
            verifyAdmission(transport, server, port, fingerprint, firstAccount, first, second);
            if (world->worldContent() && !world->worldContent()->mGeometry.empty())
                verifyReplicatedJump(transport, server, first, second);
            else
            {
                verifyDoor(transport, server, port, first, second, *world);
                verifyMovement(transport, server, port, first, second, world->fingerprint());
            }
        }
        if (server)
        {
            server.reset();
            waitFor(
                transport, server, [&] { return closedWithReason(first, "Server stopped"); },
                "Client did not receive the server shutdown reason");
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
