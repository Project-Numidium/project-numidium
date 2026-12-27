#include <components/esm4/common.hpp>
#include <components/esmloader/recordloader.hpp>
#include <components/esmloader/tes4index.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/network/actorprotocol.hpp>
#include <components/network/client.hpp>
#include <components/network/content.hpp>
#include <components/network/movementtick.hpp>
#include <components/network/server.hpp>
#include <components/network/sessionscripts.hpp>
#include <components/resource/collisionshape.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace
{
    using namespace EsmLoader;
    using FilesList = std::vector<std::filesystem::path>;

    void check(bool value, std::string_view message)
    {
        if (!value)
            throw std::runtime_error(std::string(message));
    }

    template <class F>
    void expectError(std::string_view message, F run)
    {
        try
        {
            run();
        }
        catch (const std::runtime_error& error)
        {
            if (std::string_view(error.what()).find(message) != std::string_view::npos)
                return;
            throw;
        }
        throw std::runtime_error("Expected failure: " + std::string(message));
    }

    template <class T>
    std::string bytes(T value)
    {
        return std::string(reinterpret_cast<const char*>(&value), sizeof(value));
    }

    std::string sub(std::string type, std::string data)
    {
        return type + bytes(std::uint16_t(data.size())) + data;
    }

    std::string record(std::string type, unsigned id, std::string data, unsigned flags = 0)
    {
        return type + bytes(unsigned(data.size())) + bytes(flags) + bytes(id) + bytes(0u) + data;
    }

    std::string group(std::string label, unsigned type, std::string data)
    {
        return "GRUP" + bytes(unsigned(data.size() + 20)) + label + bytes(type) + bytes(0u) + data;
    }

    std::string header(bool patch = false)
    {
        std::string data = sub("HEDR", bytes(1.f) + bytes(12u) + bytes(1000u));
        if (patch)
            data += sub("MAST", std::string("BASE.esm") + '\0') + sub("DATA", bytes(std::uint64_t(0)));
        return record("TES4", 0, data, patch ? 0 : 1);
    }

    std::string placement(unsigned id, unsigned base, std::string extra = {}, unsigned flags = 0)
    {
        return record("REFR", id, sub("NAME", bytes(base)) + sub("DATA", bytes(ESM::Position{})) + extra, flags);
    }

    std::string children(std::string data)
    {
        return group(bytes(1u), 6, group(bytes(1u), 9, data));
    }

    const Tes4Placement& findRef(const CellContent& cell, std::string_view key)
    {
        const auto& refs = cell.mTes4->mReferences;
        const auto it = std::ranges::find(refs, key, &Tes4Placement::mKey);
        check(it != refs.end(), key);
        return *it;
    }

    void compare(const CellContent& a, const CellContent& b)
    {
        check(a.mTes4->mKey == b.mTes4->mKey, "Cell identity changed");
        const auto& left = a.mTes4->mReferences;
        const auto& right = b.mTes4->mReferences;
        check(left.size() == right.size(), "Different inventory sizes");
        for (std::size_t i = 0; i < left.size(); ++i)
        {
            const auto& x = left[i];
            const auto& y = right[i];
            check(x.mKey == y.mKey && x.mBaseKey == y.mBaseKey && x.mBaseType == y.mBaseType
                    && x.mDisposition == y.mDisposition && x.mType == y.mType
                    && x.mReference.mScale == y.mReference.mScale && x.mReference.mPos == y.mReference.mPos,
                "Different placement inventories at " + x.mKey + " and " + y.mKey);
        }
    }

    void testPlugins(const std::filesystem::path& dir)
    {
        const auto base = dir / "Base.esm";
        const auto patch = dir / "Patch.esp";
        const auto other = dir / "Other.esm";
        const auto broken = dir / "Broken.esp";
        const auto cyclic = dir / "Cyclic.esp";
        const auto model = [](std::string path) { return sub("MODL", path + '\0'); };
        const auto cell
            = record("CELL", 1, sub("EDID", std::string("Room") + '\0') + sub("DATA", bytes(std::uint8_t(1))));
        const auto parent = [](unsigned flags) { return sub("XESP", bytes(12u) + bytes(flags)); };
        std::ofstream(base, std::ios::binary)
            << header()
            << group("STAT", 0, record("STAT", 2, model("first.nif")) + record("STAT", 3, model("MarkerX.nif")))
            << group("DOOR", 0, record("DOOR", 4, model("door.nif")))
            << group("CELL", 0,
                   cell
                       + children(placement(10, 2) + placement(11, 2) + placement(12, 2, {}, ESM4::Rec_Disabled)
                           + placement(13, 2, parent(0)) + placement(14, 2, parent(1))
                           + placement(15, 3, sub("EDID", std::string("Anchor") + '\0'))));
        std::ofstream(other, std::ios::binary) << header() << group("STAT", 0, record("STAT", 2, model("other.nif")));
        std::ofstream(patch, std::ios::binary)
            << header(true)
            << group("STAT", 0, record("STAT", 2, model("winner.nif")) + record("STAT", 0x01000002, model("patch.nif")))
            << group("CELL", 0,
                   children(placement(10, 2, sub("XSCL", bytes(1.25f))) + record("REFR", 11, {}, ESM4::Rec_Deleted)
                       + placement(0x0100000a, 0x01000002)));
        const auto teleport = sub("XTEL", bytes(99u) + bytes(ESM::Position{}));
        const auto invalidDoor = placement(10, 4, teleport);
        std::ofstream(broken, std::ios::binary) << header(true) << group("CELL", 0, children(invalidDoor));
        std::ofstream(cyclic, std::ios::binary)
            << header(true) << group("CELL", 0, children(placement(12, 2, parent(0))));

        const auto a = loadWorldContent(FilesList{ base, patch, other }, "room");
        const auto b = loadWorldContent(FilesList{ dir / "builtin.nscripts", other, base, patch }, "base.esm:0x1");
        compare(a, b);
        const auto& statics = b.mRecords->collection("STAT");
        check(statics.at("other.esm:0x2").mModel == "other.nif", "Independent master");
        check(statics.at("base.esm:0x2").mModel == "winner.nif", "Base override");
        const auto manifest = Network::Content::prepare({ other, base, patch });
        check(manifest.mScripts->mRecords->collection("STAT").at("base.esm:0x2").mModel == "winner.nif",
            "Client catalog override");
        check(b.mPlacements.size() == 3 && b.mPlacements.front().mScale == 1.25f, "Placement override");
        check(findRef(b, "base.esm:0xa").mReference.mId.mContentFile == 2, "Master mapping");
        check(findRef(b, "patch.esp:0xa").mReference.mId.mContentFile == 3, "Local mapping");
        check(findRef(b, "base.esm:0xb").mDisposition == Tes4Disposition::Deleted, "Deleted override");
        check(findRef(b, "base.esm:0xd").mDisposition == Tes4Disposition::Disabled, "Disabled parent");
        check(findRef(b, "base.esm:0xe").mDisposition == Tes4Disposition::Placed, "Inverse parent");
        check(b.markerPlacement("Room", "anchor").has_value(), "Marker identity");
        check(findRef(b, "base.esm:0xf").mDisposition == Tes4Disposition::Marker, "Marker exclusion");
        expectError("BASE.esm", [&] { loadWorldContent(FilesList{ patch }, "Room"); });
        expectError("Unknown TES4 interior", [&] { a.readCell("Missing"); });
        expectError("Broken TES4 XTEL", [&] { loadWorldContent(FilesList{ base, broken }, "Room"); });
        expectError("Cyclic TES4 enable parent", [&] { loadWorldContent(FilesList{ base, cyclic }, "Room"); });
    }

    void verifyRoster(Network::WorldSession session)
    {
        using namespace Network;
        session.startObjects();
        SessionScripts scripts(session);
        session.prepareSpawn(scripts.movement());
        const auto& graph = *session.graph();
        check(graph.mSimulate && graph.mGameSettings.empty() && !graph.mCombatEnabled && !graph.mExecuteInventory
                && !graph.mPlaceActors && !graph.mTimePassage && !graph.mRestAction,
            "Incorrect simulation services");
        check(scripts.activation().decide({ .mTargetType = "Door", .mSource = "Player" })
                == LuaV2::ActivationDecision::Reject,
            "Unimplemented activation must fail closed");
        const auto account = AccountId::generate();
        const auto* first = session.createCharacter(account, "Prisoner");
        check(first && first->mActor.mYaw == 1.25f && first->mActor.mPitch == -0.25f, "Marker orientation lost");
        const auto character = first->mCharacter;
        const auto actor = first->mActor.mId;
        session.addPlayer(*first);
        scripts.step(movementSeconds);
        const auto clock = graph.find("simulation");
        check(clock->mState.mAttributes.contains("Seconds") && !clock->mState.mAttributes.contains("Year"),
            "Unexpected simulation clock");
        const auto moved = session.stepPlayer(actor, MovementIntent{ 1, { .mRight = 1, .mYaw = -1, .mPitch = 0.25f } },
            scripts.movement(), movementSeconds);
        check(moved && moved->mYaw == -1, "Rejected valid movement");
        session.removePlayer(actor);
        const auto* restored = session.selectCharacter(account, character);
        check(restored && restored->mActor.mId != actor && restored->mActor.mX == moved->mX
                && restored->mActor.mY == moved->mY && restored->mActor.mYaw == -1 && restored->mActor.mPitch == 0.25f,
            "Resume replaced saved pose or reused a runtime actor");
    }

    Physics::Point verifyConnection(Network::Transport& transport, Network::WorldSession session,
        const Network::Content::Manifest& clientContent, bool singlePlayer, Network::WorldSave& save)
    {
        using namespace Network;
        using Clock = std::chrono::steady_clock;
        const auto port
            = static_cast<std::uint16_t>(singlePlayer ? 0 : 32000 + Clock::now().time_since_epoch().count() % 10000);
        Server server(transport, port, std::move(session), save, singlePlayer);
        save.mConfig.mWorldId = server.worldId();
        Client client(transport, port, makeHello(clientContent.mFingerprint, AccountId::generate()), false,
            singlePlayer ? server.connectLocal() : 0);
        const auto graph = client.world();
        graph->mRecords = clientContent.mScripts->mRecords;
        const auto wait = [&](auto ready) {
            const auto deadline = Clock::now() + std::chrono::seconds(6);
            do
            {
                transport.poll();
                if (singlePlayer)
                    server.pollBeforeEntry();
                else
                    server.poll();
                client.poll();
                if (ready())
                    return;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            } while (Clock::now() < deadline);
            throw std::runtime_error("Timed out waiting for TES4 admission or movement");
        };
        wait([&] { return client.connected(); });
        const auto assignment = client.assignment().value();
        const auto actor = graph->find("actor:" + std::to_string(assignment.mActor));
        check(actor && actor->mState.mRecord == "record:oblivion.esm:0x7" && !actor->mState.mMorrowind
                && actor->mState.mParent == "cell:ImperialDungeon01" && actor->mState.mRotation.mZ == 1.25f,
            "Wrong replicated player base or transform");

        auto scripts = std::make_shared<LuaV2::Bundle>(*clientContent.mScripts);
        scripts->mSources.push_back({ LuaV2::ScriptKind::Client, "pause.lua", R"(
            local services = Numidium.Services
            assert(not services.WeatherService and not services.CombatService and not services.InventoryService)
            local pause = services.TimeService:Pause()
            assert((pause ~= nil) == services.MultiplayerService.IsPrivate)
            services.RunService.PreRender:Connect(function()
                if pause then pause:Release() end
            end)
        )",
            "test" });
        SessionScripts replica(scripts, assignment.mWorld, assignment.mCharacter, nullptr,
            singlePlayer ? SessionMode::Private : SessionMode::Multiplayer, graph);
        check(graph->mPause.expired() != singlePlayer, "Incorrect client pause permission");
        const auto start = actor->mState.mPosition;
        const LuaV2::Movement input{ .mRight = 1, .mRun = true, .mYaw = 0.5f, .mPitch = 0.25f };
        LuaV2::Runtime runtime(LuaV2::Role::Client, clientContent.mScripts);
        LuaV2::MovementService prediction;
        runtime.withState([&](lua_State* lua) { prediction.loadRules(lua, *graph); });
        const auto delta = prediction.simulate(input, movementSeconds, start, {});
        check(delta && delta->mX > 0, "Client prediction failed");
        if (singlePlayer)
        {
            const auto paused = server.advanceLocal(0.1, input, 0, !graph->mPause.expired());
            check(paused.mPosition == start, "Paused player moved");
        }
        replica.step(movementSeconds);
        check(graph->mPause.expired(), "Pause handle was not released");
        for (unsigned i = 1; i <= stepsPerSnapshot; ++i)
        {
            if (singlePlayer)
                server.advanceLocal(movementSeconds, input, 0, false);
            else
                client.send(makeMovement({ i, input }));
        }
        wait([&] { return actor->mState.mRevision >= stepsPerSnapshot; });
        check(actor->mState.mPosition.mX > start.mX && actor->mState.mGrounded, "No grounded movement");
        check(std::abs(actor->mState.mPosition.mX - start.mX - delta->mX * stepsPerSnapshot) < 0.01,
            "Client and server velocities diverged");
        server.checkpoint();
        server.saveCharactersOnExit();
        return actor->mState.mPosition;
    }

    void testSession(const std::filesystem::path& dir)
    {
        using namespace Network;
        const auto file = dir / "Oblivion.esm";
        const auto editor = [](std::string id) { return sub("EDID", id + '\0'); };
        const auto cell = record("CELL", 1, editor("ImperialDungeon01") + sub("DATA", bytes(std::uint8_t(1))));
        const auto marker = record("REFR", 10,
            editor("CGPlayerStartMarker") + sub("NAME", bytes(3u))
                + sub("DATA", bytes(ESM::Position{ { 32, -16, 8 }, { -0.25f, 0, 1.25f } })));
        std::ofstream(file, std::ios::binary)
            << header() << group("STAT", 0, record("STAT", 3, sub("MODL", std::string("MarkerX.nif") + '\0')))
            << group("NPC_", 0, record("NPC_", 7, editor("Player"))) << group("CELL", 0, cell + children(marker));
        const auto server = Content::prepare({ file });
        const auto client = Content::prepare({ file });
        check(server.mFingerprint == Content::fingerprint({ file })
                && server.mScripts->mRecords->sessionRules() == client.mScripts->mRecords->sessionRules()
                && client.mScripts->mRecords->sessionRules(),
            "Inconsistent policy selection");
        auto data = std::make_shared<WorldContent>(loadWorldContent(FilesList{ file }, "ImperialDungeon01"));
        const auto mixed = dir / "Mixed.esm";
        std::ofstream(mixed, std::ios::binary) << "TES3";
        expectError("Mixed TES3 and TES4", [&] { Content::prepare({ file, mixed }); });
        expectError("different game rules", [&] { Content::preparePlayerStart(*data, {}); });
        auto missing = *data;
        missing.mTes4.reset();
        expectError("CGPlayerStartMarker", [&] { Content::preparePlayerStart(missing, server); });
        Content::preparePlayerStart(*data, server);
        auto floor = std::make_shared<Resource::CollisionShape>();
        floor->mRoot = Physics::Box{ { 512, 512, 4 } };
        data->mGeometry.push_back({ 99, std::move(floor), { { 0, 0, -4 } } });
        WorldSession session(server.mFingerprint, DoorState{}, {}, server.mScripts, {}, data);
        verifyRoster(session);
        Transport transport;
        WorldSave save{ dir, { { file }, data->mCellName } };
        const auto local = verifyConnection(transport, session, client, true, save);
        save.mConfig.mWorldId.reset();
        const auto remote = verifyConnection(transport, session, client, false, save);
        check(std::abs(local.mX - remote.mX) < 0.01f && local.mY == remote.mY && local.mZ == remote.mZ,
            "Private and dedicated movement diverged");

        WorldStore restored(save, session);
        check(session.identity().mPositions.size() == 1, "Missing saved character");
        const auto& pose = session.identity().mPositions.begin()->second;
        check(pose.mYaw == 0.5f && pose.mPitch == 0.25f && std::abs(remote.mX - pose.mX) < 1,
            "Saved position or facing lost on restart");
    }

    void testInstalled(const std::filesystem::path& path)
    {
        Network::Content::Config config;
        config.mContent = { path };
        config.mCell = "ImperialDungeon01";
        config.mArchives = { "Oblivion - Meshes.bsa" };
        auto session = Network::Content::loadWorld(config);
        const auto& world = *session.worldContent();
        const auto& records = *session.scripts()->mRecords;
        const auto& data = *world.mTes4;
        check(world.mRecords == session.scripts()->mRecords, "Server catalog was reloaded");
        check(data.mKey == "oblivion.esm:0x1fbb9", "Prison identity");
        check(!data.mDisplayName.empty() && data.mLighting.ambient != 0, "Interior metadata");
        check(data.mReferences.size() == 467 && data.mOtherChildren.at(ESM4::REC_PGRD) == 1, "Stock child inventory");
        check(world.mDoors.size() == 11 && world.mPortals.size() == 4, "Stock door inventory");
        check(world.mDoors.at(0x1fc44).mAttributes.contains("Locked"), "Gate lock");
        const auto wall = world.scenery(0x1fc41, records);
        check(wall && wall->mKind == LuaV2::Kind::Activator && wall->mRecord == "record:oblivion.esm:0x25e12",
            "Wall activator record");
        check(!world.mGeometry.empty(), "No headless collision entries");
        check(findRef(world, "oblivion.esm:0x1fc41").mReference.mEditorId == "CGPrisonSecretWallRef", "Secret wall");
        check(findRef(world, "oblivion.esm:0x4e90d").mReference.mEditorId == "CGPrisonWallSwitchRef", "Switch");
        const auto marker = world.markerPlacement(world.mCellName, "CGPlayerStartMarker");
        check(marker && std::abs(marker->mPosition.mX - 567.867f) < 0.01f && std::abs(marker->mYaw - 1.329f) < 0.001f,
            "Starting marker pose");
        check(world.mPortals.at(0x4f7a2).mCell == world.mCellName && world.mPortals.at(0x4f795).mCell == world.mCellName
                && world.mPortals.at(0x26c11).mCell == "ImperialDungeon02"
                && world.mPortals.at(0x248b2).mCell == "ImperialDungeon04",
            "Teleport destinations");
        check(world.readCell("ImperialDungeon02").mPortals.at(0x225f4).mCell == world.mCellName, "Return portal");
        check(
            world.readCell("ImperialDungeon04").mPortals.at(0x25041).mCell == world.mCellName, "Second return portal");
        const auto& arrival = world.mPortals.at(0x26c11);
        check(std::abs(arrival.mPosition.mX - 277.042f) < 0.01f && std::abs(arrival.mYaw - 1.571f) < 0.001f,
            "Use the XTEL arrival transform rather than the door transform");
        std::map<std::string, int> counts;
        for (const auto& ref : data.mReferences)
        {
            const auto* base = records.find(ref.mBaseKey);
            if (base)
            {
                ++counts[std::string(base->mType->mCollection)];
                if (ref.mBaseType == "LIGH")
                    check(base->mFields.contains("Radius") && base->mFields.contains("Color"), "Light metadata");
            }
            else
                check(ref.mDisposition == Tes4Disposition::Unsupported && ref.mBaseType == "SBSP", ref.mBaseKey);
            const auto it = std::ranges::find(world.mPlacements, ref.mReference.mId.toUint32(), &Placement::mId);
            check(
                (it != world.mPlacements.end()) == (ref.mDisposition == Tes4Disposition::Placed), "Exclusion mismatch");
            check(ref.mDisposition != Tes4Disposition::MissingBase, ref.mBaseKey);
        }
        check(
            counts["STAT"] == 387 && counts["LIGH"] == 19 && counts["NPC_"] == 9 && counts["CREA"] == 5, "Base types");
        const auto client = loadWorldContent(FilesList{ "builtin.nscripts", path }, config.mCell);
        compare(world, client);
        check(world.mEntry && world.mEntry->rot[2] == marker->mYaw && world.mPlayerRecord == "record:oblivion.esm:0x7",
            "Incorrect stock player start");
        session.startObjects();
        Network::SessionScripts scripts(session, Network::SessionMode::Private);
        session.prepareSpawn(scripts.movement());
        const auto* player = session.createCharacter(Network::AccountId::generate(), "Prisoner");
        check(player && player->mActor.mYaw == marker->mYaw, "Stock prison spawn failed");
        session.addPlayer(*player);
        scripts.step(Network::movementSeconds);
        std::cout << data.mDisplayName << ": " << data.mReferences.size() << " references, " << world.mPlacements.size()
                  << " models, " << world.mGeometry.size() << " collision entries, " << world.mPortals.size()
                  << " portals\n";
    }
}

int main(int argc, char** argv)
{
    try
    {
        const auto dir = std::filesystem::temp_directory_path() / "numidium" / "tests"
            / std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        std::filesystem::create_directories(dir);
        testPlugins(dir);
        testSession(dir);
        if (argc == 2)
            testInstalled(argv[1]);
        std::cout << "Interior checks passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
