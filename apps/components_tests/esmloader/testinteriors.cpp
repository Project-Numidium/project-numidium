#include <components/nif/facegen.hpp>
#include <components/misc/convert.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>
#include <components/esm4/common.hpp>
#include <components/esmloader/interior.hpp>
#include <components/esmloader/recordloader.hpp>
#include <components/esmloader/tes4index.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/runtime.hpp>
#include <components/luav2/worldbindings.hpp>
#include <components/luav2/sessionrules.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/network/actorprotocol.hpp>
#include <components/network/client.hpp>
#include <components/network/content.hpp>
#include <components/network/inventorysave.hpp>
#include <components/network/movementtick.hpp>
#include <components/network/server.hpp>
#include <components/network/session.hpp>
#include <components/network/sessionscripts.hpp>
#include <components/network/worldprotocol.hpp>
#include <components/nif/animation.hpp>
#include <components/nif/collisionloader.hpp>
#include <components/nif/data.hpp>
#include <components/nif/egm.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/locomotion.hpp>
#include <components/nif/node.hpp>
#include <components/nif/physics.hpp>
#include <components/nif/renderdata.hpp>
#include <components/persistence/database.hpp>
#include <components/persistence/query.hpp>
#include <components/luav2/replicacell.hpp>
#include <components/render/actormotion.hpp>
#include <components/resource/collisionshape.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/scenecontrollers.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <thread>

#include <components/files/collections.hpp>
#include <components/toutf8/toutf8.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/registerarchives.hpp>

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

    std::string header(bool patch = false, std::string master = "BASE.esm")
    {
        std::string data = sub("HEDR", bytes(1.f) + bytes(12u) + bytes(1000u));
        if (patch)
            data += sub("MAST", master + '\0') + sub("DATA", bytes(std::uint64_t(0)));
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
        const auto jumpHeight = [](std::string id, float value) {
            return group("GMST", 0, record("GMST", 5, sub("EDID", id + '\0') + sub("DATA", bytes(value))));
        };
        const auto skill = [](unsigned id, unsigned index, const std::string& message) {
            return record("SKIL", id,
                sub("INDX", bytes(index)) + sub("MNAM", message + '\0')
                    + sub("DATA", bytes(index) + bytes(0u) + bytes(0u) + bytes(1.f) + bytes(2.f)));
        };
        std::ofstream(base, std::ios::binary)
            << header()
            << group("SKIL", 0, skill(6, 14, "Old") + skill(7, 16, "Deleted"))
            << jumpHeight("fJumpHeightMin", 64)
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
            << jumpHeight("fJumpheightMin", 90)
            << group("SKIL", 0, skill(6, 14, "Updated") + record("SKIL", 7, {}, ESM4::Rec_Deleted))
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
        for (const auto* catalog : { b.mRecords.get(), manifest.mScripts->mRecords.get() })
        {
            const auto& skills = catalog->collection("SKIL");
            const auto& blade = skills.at("base.esm:0x6").mFields;
            check(skills.size() == 1 && std::get<std::string>(blade.at("SkillName")) == "Blade"
                    && std::get<std::string>(blade.at("MasterMessage")) == "Updated",
                "Client and server must honor skill overrides and deletions");
            const auto& settings = catalog->collection("GameSettings");
            check(settings.size() == 1 && std::get<double>(settings.at("fjumpheightmin").mFields.at("Value")) == 90,
                "Client and server must resolve the same case-insensitive GMST override");
        }
        check(manifest.mScripts->mRecords->collection("STAT").at("base.esm:0x2").mModel == "winner.nif",
            "Client catalog override");
        check(b.mPlacements.size() == 5 && b.mPlacements.front().mScale == 1.25f, "Placement override");
        check(findRef(b, "base.esm:0xa").mReference.mId.mContentFile == 2, "Master mapping");
        check(findRef(b, "patch.esp:0xa").mReference.mId.mContentFile == 3, "Local mapping");
        check(findRef(b, "base.esm:0xb").mDisposition == Tes4Disposition::Deleted, "Deleted override");
        check(b.mEnableLinks.at(0x0200000d).mDisabled, "Disabled parent");
        check(findRef(b, "base.esm:0xe").mDisposition == Tes4Disposition::Placed, "Inverse parent");
        const auto remote = b.readPlacement(0x0300000a);
        check(remote && remote->mRecord == "patch.esp:0x2" && remote->mCell == "cell:Room"
                && !b.readPlacement(0x0200000b) && !b.readPlacement(0x02000002),
            "Placement lookup must remap local forms and exclude deleted and base records");
        check(b.readPlacement(0x0200000d)->mDisabled && !b.readPlacement(0x0200000e)->mDisabled,
            "Reference snapshots must respect enable parents");
        check(b.markerPlacement("Room", "anchor").has_value(), "Marker identity");
        check(findRef(b, "base.esm:0xf").mDisposition == Tes4Disposition::Marker, "Marker exclusion");
        expectError("BASE.esm", [&] { loadWorldContent(FilesList{ patch }, "Room"); });
        expectError("Unknown TES4 interior", [&] { a.readCell("Missing"); });
        expectError("Broken TES4 XTEL", [&] { loadWorldContent(FilesList{ base, broken }, "Room"); });
        expectError("Cyclic TES4 enable parent", [&] { loadWorldContent(FilesList{ base, cyclic }, "Room"); });
    }

    void testAuthoredCollision()
    {
        // Synthetic data uses the same links as the stock architecture and gate.
        Nif::NiNode root{};
        root.mTransform = Nif::NiTransform::getIdentity();
        root.mTransform.mTranslation.set(3, 0, 0);
        root.mExtra = nullptr;
        root.mController = nullptr;
        Nif::NiIntegerExtraData flags{};
        flags.mData = 2;
        flags.mRecordType = Nif::RC_BSXFlags;
        root.mExtraList.emplace_back(&flags);
        Nif::bhkCollisionObject object{};
        Nif::bhkRigidBody body{};
        body.mRecordType = Nif::RC_bhkRigidBody;
        body.mHavokFilter.mLayer = 1;
        body.mInfo.mTranslation = { 20, 0, 0, 0 };
        object.mBody = &body;
        root.mCollision = &object;

        Nif::NiTriStripsData data{};
        data.mVertices = { { -64, -64, 0 }, { 64, -64, 0 }, { -64, 64, 0 }, { 64, 64, 0 } };
        data.mStrips = { { 0, 1, 2, 3 } };
        Nif::bhkNiTriStripsShape strips{};
        strips.mData.emplace_back(&data);
        Nif::bhkMoppBvTreeShape tree{};
        tree.mShape = &strips;
        body.mShape = &tree;
        Nif::NIFFile file(VFS::Path::NormalizedView("meshes/test.nif"));
        file.mVersion = Nif::NIFFile::VER_OB;
        file.mRoots.push_back(&root);
        Nif::CollisionLoader loader;
        auto shape = loader.load(file);
        check(shape->mChildren.size() == 1, "Missing MOPP child");
        const auto mesh = std::get<std::shared_ptr<const Physics::TriangleMesh>>(shape->mChildren.front().mShape);
        check(mesh->mTriangles.size() == 2, "Missing triangle strip");
        for (const auto& t : mesh->mTriangles)
        {
            const auto& v = mesh->mVertices;
            check(((v[t[1]] - v[t[0]]) ^ (v[t[2]] - v[t[0]])).z() > 0, "Reversed strip winding");
        }
        Physics::Scene scene({ { 1, shape, {}, 2 } });
        check(scene.rayCast({ -110, 0, 8 }, { -110, 0, -8 }) && !scene.rayCast({ 140, 0, 8 }, { 140, 0, -8 }),
            "Model units, placement scale or plain body offset changed");
        strips.mHavokFilters.push_back({ 12, 0, 0 });
        check(!loader.load(file)->hasCollision(), "Trigger strip blocked movement");
        strips.mHavokFilters.clear();
        data.mStrips.front().back() = 4;
        expectError("triangle index", [&] { loader.load(file); });

        Nif::bhkBoxShape box{};
        box.mExtents = { 1, 2, 3 };
        Nif::bhkConvexTransformShape offset{};
        offset.mShape = &box;
        offset.mTransform = glm::translate(glm::mat4(1.f), glm::vec3(1, 0, 0));
        Nif::bhkListShape list{};
        list.mSubshapes.emplace_back(&offset);
        body.mShape = &list;
        body.mRecordType = Nif::RC_bhkRigidBodyT;
        body.mInfo.mTranslation = { 2, 0, 0, 0 };
        body.mInfo.mRotation = glm::angleAxis(std::numbers::pi / 2, glm::dvec3(0, 0, 1));
        const auto bounds = Physics::Scene::localBounds(loader.load(file));
        check(std::abs(bounds.mCenter.mX - 17) < 0.01f && std::abs(bounds.mCenter.mY - 7) < 0.01f
                && std::abs(bounds.mHalfExtents.mX - 14) < 0.01f,
            "Nested transformed box used the wrong coordinate system");
        body.mHavokFilter.mLayer = 15;
        check(!loader.load(file)->hasCollision(), "Non-collidable body blocked movement");
        Nif::bhkSimpleShapePhantom phantom{};
        phantom.mShape = &box;
        object.mBody = &phantom;
        check(!loader.load(file)->hasCollision(), "Phantom blocked movement");
    }

    void testDynamics()
    {
        using namespace Physics;
        auto floor = std::make_shared<Resource::CollisionShape>();
        floor->mRoot = Box{ { 300, 300, 1 } };
        auto cube = std::make_shared<Resource::CollisionShape>();
        cube->mChildren.push_back({ Box{ { 4, 4, 4 } }, {}, { 1, 1, 1 }, 7 });
        cube->mParts.push_back({ 1, 7, 4, true, 2, 0.6f, 0.1f, 0.1f, 0.1f, {} });
        Geometry geometry{ { 1, floor, { { 0, 0, -1 } } }, { 2, cube, { { 0, 0, 40 } } },
            { 3, cube, { { 80, 0, 40 } }, 1, Layer::World, true } };
        DynamicsSettings settings{ 784, 1, 180 };
        settings.mSettle = true;
        settings.mLayers[4] = true;
        Scene legacy(geometry);
        Scene scene(geometry, {}, {}, {}, settings, true);
        Scene replica(geometry, {}, {}, {}, settings);
        check(legacy.rigidPoses().empty(), "Dynamics must be opt-in");
        constexpr float dt = 1.f / 60;
        for (int tick = 0; tick < 150; ++tick)
            scene.simulate(dt, {});
        const auto& box = scene.rigidPoses().at(2).front();
        check(std::abs(box.mPose.mPosition.mZ - 4) < 0.2f && !box.mAwake, "Gravity, support or sleeping");
        check(scene.rigidPoses().at(3).front().mPose.mPosition.mZ == 40, "No-settle body fell");
        Query ray{ { 0, 0, 80 }, { 0, 0, 1 } };
        const auto hit = scene.cast(ray);
        check(hit && hit->mBodyId == 2, "Moved ray target");
        ray.mIgnoreDynamic = true;
        check(!scene.cast(ray) && legacy.cast(ray), "Movement filter affected static collision");
        for (int tick = 0; tick < 18; ++tick)
        {
            const float x = -30.f + tick * 3;
            Pusher actor{ { { x, 0, 0 }, { 8, 40 } }, { x - 3, 0, 0 } };
            scene.simulate(dt, { &actor, 1 });
        }
        check(box.mPose.mPosition.mX > 20 && box.mAwake, "Actor did not push sleeping body");
        LuaV2::ObjectState snapshot{ .mId = "2", .mKind = LuaV2::Kind::WorldObject, .mNetworkId = 2 };
        snapshot.mRigidBodies = scene.rigidPoses().at(2);
        auto packet = Network::makeObjectUpdate(snapshot, false, {});
        const auto update = Network::readObjectUpdate(packet);
        check(update && update->mState.mRigidBodies.front().mPose == box.mPose, "Lost snapshot pose");
        replica.setRigidPoses(2, update->mState.mRigidBodies);
        packet.pop_back();
        check(!Network::readObjectUpdate(packet), "Accepted truncated rigid snapshot");
        snapshot.mRigidBodies.push_back(box);
        check(!Network::readObjectUpdate(Network::makeObjectUpdate(snapshot, false, {})), "Accepted duplicate node");
        const auto lower = scene.getBounds(scene.handle(2))->mMin;
        const auto copy = replica.getBounds(replica.handle(2))->mMin;
        check(std::hypot(lower.mX - copy.mX, lower.mY - copy.mY, lower.mZ - copy.mZ) < 0.01f,
            "Replica collision did not follow motion");
        Scene restored(geometry, {}, {}, {}, settings, true);
        restored.setRigidPoses(2, scene.rigidPoses().at(2));
        restored.simulate(dt, {});
        check(restored.rigidPoses().at(2).front().mPose.mPosition.mX > box.mPose.mPosition.mX, "Restore lost momentum");
        scene.setEnabled(2, false);
        scene.simulate(dt, {});
        scene.remove(2);
        check(!scene.rigidPoses().contains(2), "Removed placement still simulated");
    }

    void finishCreation(Network::WorldSession& session, Network::SessionScripts& scripts, unsigned id)
    {
        scripts.dispatchWorldEvents();
        session.graph()->deliver(
            { "Oblivion.Interaction", { "Create", "Prisoner", "Imperial", "Male" }, "player:" + std::to_string(id) });
        scripts.dispatchWorldEvents();
    }

    void verifyRoster(Network::WorldSession session)
    {
        using namespace Network;
        session.startObjects();
        SessionScripts scripts(session);
        session.prepareSpawn(scripts.movement());
        const auto& graph = *session.graph();
        check(graph.mSimulate && graph.mGameSettings.empty() && !graph.mCombatEnabled && graph.mExecuteInventory
                && !graph.mPlaceActors && !graph.mTimePassage && !graph.mRestAction,
            "Incorrect simulation services");
        check(scripts.activation().decide({ .mTargetType = "Door", .mSource = "Player" })
                == LuaV2::ActivationDecision::Reject,
            "Unimplemented activation must fail closed");
        const auto account = AccountId::generate();
        const auto* first = session.createCharacter(account, "Prisoner");
        check(first && first->mActor.mYaw == 1.25f && first->mActor.mPitch == -0.25f, "Marker orientation lost");
        check(first->mActor.mX == 32 && first->mActor.mY == -16 && first->mActor.mZ == 1,
            "Spawn search moved away from the fixed start");
        const auto character = first->mCharacter;
        const auto actor = first->mActor.mId;
        session.addPlayer(*first);
        scripts.step(movementSeconds);
        const auto clock = graph.find("simulation");
        const auto& calendar = clock->mState.mAttributes;
        check(calendar.contains("Seconds") && std::get<double>(calendar.at("Year")) == 433
                && std::get<double>(calendar.at("Month")) == 8 && std::get<double>(calendar.at("Day")) == 27,
            "Unexpected Oblivion starting date");
        finishCreation(session, scripts, actor);
        const auto moved = session.stepPlayer(actor, MovementIntent{ 1, { .mRight = 1, .mYaw = -1, .mPitch = 0.25f } },
            scripts.movement(), movementSeconds);
        check(moved && moved->mYaw == -1, "Rejected valid movement");
        session.removePlayer(actor);
        const auto* restored = session.selectCharacter(account, character);
        check(restored && restored->mActor.mId != actor && restored->mActor.mX == moved->mX
                && restored->mActor.mY == moved->mY && restored->mActor.mYaw == -1 && restored->mActor.mPitch == 0.25f,
            "Resume replaced saved pose or reused a runtime actor");
    }

    template <class Test>
    auto withConnection(Network::Transport& transport, Network::WorldSession session,
        const Network::Content::Manifest& clientContent, bool singlePlayer, std::optional<Network::WorldSave> save,
        Test test, Network::AccountId account = Network::AccountId::generate())
    {
        using namespace Network;
        using Clock = std::chrono::steady_clock;
        const auto port
            = static_cast<std::uint16_t>(singlePlayer ? 0 : 32000 + Clock::now().time_since_epoch().count() % 10000);
        Server server(transport, port, std::move(session), save, singlePlayer);
        Client client(transport, port, makeHello(clientContent.mFingerprint, account), false,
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
        return test(server, client, wait);
    }

    void finishCreation(Network::Server& server, Network::Client& client, const auto& wait, bool local = false)
    {
        const auto actor = client.world()->find("actor:" + std::to_string(client.assignment()->mActor));
        client.send(
            Network::makeRemoteEvent({ "Oblivion.Interaction", { "Create", "Prisoner", "Imperial", "Male" }, {} }));
        wait([&] {
            if (local)
                server.advanceLocal(0.1, std::nullopt, 0, true);
            client.poll();
            return actor->mState.mAttributes.contains("CharacterName");
        });
        check(!actor->mState.mAttributes.contains("PlayerControlsDisabled")
                && !actor->mState.mAttributes.contains("PlayerLookingDisabled"),
            "Finished character still has disabled controls");
    }

    Physics::Point verifyConnection(Network::Transport& transport, Network::WorldSession session,
        const Network::Content::Manifest& clientContent, bool singlePlayer, Network::WorldSave& save)
    {
        using namespace Network;
        return withConnection(transport, std::move(session), clientContent, singlePlayer, save,
            [&](Server& server, Client& client, const auto& wait) {
                save.mConfig.mWorldId = server.worldId();
                const auto graph = client.world();
                const auto assignment = client.assignment().value();
                const auto actor = graph->find("actor:" + std::to_string(assignment.mActor));
                check(actor && actor->mState.mRecord == "record:oblivion.esm:0x7" && !actor->mState.mMorrowind
                        && actor->mState.mParent == "cell:ImperialDungeon01" && actor->mState.mRotation.mZ == 1.25f,
                    "Wrong replicated player base or transform");

                const auto corpse = graph->find("22");
                check(corpse && corpse->mState.mAttributes.contains("Dead") && !graph->find("18"),
                    "Replica lost an authored corpse or included a remote actor");
                const auto hidden = graph->find("13");
                check(hidden && hidden->mState.mAttributes.contains("Disabled") && !graph->find("16"),
                    "Initial replica lost disabled scenery or exposed an unloaded reference");
                finishCreation(server, client, wait, singlePlayer);
                auto scripts = std::make_shared<LuaV2::Bundle>(*clientContent.mScripts);
                scripts->mSources.push_back({ LuaV2::ScriptKind::Client, "pause.lua", R"(
            local services = Numidium.Services
            assert(not services.WeatherService and not services.CombatService and services.InventoryService)
            assert(not Numidium.MorrowindServices and not services.NavigationService and not services.ContactService)
            local actor = services.PlayerService.LocalPlayer.Actor
            assert(actor:IsA('Actor') and actor:IsA('OblivionActor') and not actor:IsA('MorrowindActor'))
            assert(actor.Life == actor.Life and actor.Life.Health == actor:GetAttribute('Health'))
            assert(actor.Life.Kill == nil and actor.Combat.Start == nil)
            assert(not pcall(function() actor.Life.Health = 100 end))
            local corpse = services.WorldService:GetObjectById('22')
            assert(corpse:IsA('OblivionNPC') and corpse:IsA('NPC') and corpse:IsA('OblivionActor'))
            assert(corpse.Life.IsDead and not corpse:IsA('OblivionCreature'))
            assert(corpse.Record:IsA('TES4NPCRecord') and not corpse.Record:IsA('OblivionNPC'))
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
                // Prediction needs the same actor stats and worn slots as the authority.
                const auto delta = prediction.simulate(input, movementSeconds, start, {}, actor->mState.mId);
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
            });
    }

    void testSharedStart(Network::Transport& transport, const Network::WorldSession& initial,
        const Network::Content::Manifest& content, Network::WorldSave save)
    {
        using namespace Network;
        const auto first = AccountId::generate();
        const auto second = AccountId::generate();
        std::optional<WorldId> id;
        std::optional<PlayerAssignment> host, guest;
        // Keep this two-account store separate from the single-account tests of the same seed.
        save.mUserData /= "shared";
        Physics::Point position{};
        for (bool restart : { false, true })
        {
            save.mConfig.mWorldId = id;
            withConnection(
                transport, initial, content, false, save,
                [&](Server& server, Client& a, const auto& wait) {
                    Client b(transport, server.port(), makeHello(content.mFingerprint, second));
                    b.world()->mRecords = content.mScripts->mRecords;
                    wait([&] {
                        b.poll();
                        return b.connected() && a.actors().size() == 2 && b.actors().size() == 2;
                    });
                    const auto firstActor = a.assignment()->mActor;
                    const auto secondActor = b.assignment()->mActor;
                    const auto start = a.actors().at(firstActor);
                    const auto other = b.actors().at(secondActor);
                    check(std::hypot(start.mX - other.mX, start.mY - other.mY) >= 48, "Overlapping prison admissions");
                    if (restart)
                    {
                        check(server.worldId() == id && a.assignment()->mCharacter == host->mCharacter
                                && b.assignment()->mCharacter == guest->mCharacter
                                && std::abs(other.mX - position.mX) < 1 && std::abs(other.mY - position.mY) < 1
                                && other.mYaw == 0 && start.mYaw == 1.25f,
                            "Player identity, pose or facing changed on restart");
                        return;
                    }
                    id = server.worldId();
                    host = a.assignment();
                    guest = b.assignment();
                    finishCreation(server, b, wait);
                    for (unsigned i = 1; i <= stepsPerSnapshot; ++i)
                        b.send(makeMovement({ i, { .mForward = 1, .mYaw = 0 } }));
                    wait([&] {
                        b.poll();
                        return a.actors().at(secondActor).mMovementSequence >= stepsPerSnapshot
                            && b.actors().at(secondActor).mMovementSequence >= stepsPerSnapshot;
                    });
                    // The replica carries the fractional remainder. The roster stores whole world units.
                    const auto actor = "actor:" + std::to_string(secondActor);
                    position = b.world()->find(actor)->mState.mPosition;
                    check(position.mY > other.mY && a.world()->find(actor)->mState.mPosition == position
                            && b.actors().at(firstActor).mY == start.mY,
                        "Peer movement did not converge");
                },
                first);
        }

        auto changed = initial.saveFingerprint();
        changed[0] ^= 1;
        WorldSession mismatch(
            initial.fingerprint(), initial.door(), {}, initial.scripts(), changed, initial.worldContent());
        expectError("content does not match", [&] { WorldStore invalid(save, mismatch); });
    }

    void testGameIsolation(const std::filesystem::path& dir)
    {
        using namespace Network;
        std::filesystem::create_directories(dir);
        const FilesList mw{ "MORROWIND.esm", "extra.esp" };
        const FilesList tes4{ "Oblivion.esm" };
        Session first(mw, dir);
        Session second(tes4, dir);
        check(first.gameId() == "morrowind" && second.gameId() == "oblivion", "Incorrect active game");
        check(Content::gameId({ "Other.ngame", "extra.naddon" }) != first.gameId(),
            "Standalone game inherited a save namespace");
        expectError("multiple game identities", [] { Content::gameId({ "Morrowind.esm", "Oblivion.esm" }); });

        const auto account = first.account();
        const auto character = CharacterId::generate();
        const auto makeSave = [&](const FilesList& files, bool solo) {
            WorldIdentity identity;
            identity.mCharacters[account].push_back({ character, "Prisoner" });
            identity.mPositions[character] = { 11, 22, 33, "cell:Start", 1.25f, -0.25f, true };
            WorldSession world({}, 0, identity);
            WorldStore store({ dir, { files, "Start" } }, world, solo);
            if (solo)
            {
                const auto directory = dir / "multiplayer" / "worlds" / identity.mId.toString();
                std::filesystem::create_directories(directory);
                std::ofstream(directory / "singleplayer") << "Start";
                createSnapshot(store.database(), directory, account, character, "Test", "Manual", {}, 1);
                store.publishPrivateSave();
            }
            return identity.mId;
        };
        const auto original = makeSave(mw, true);
        const auto foreign = makeSave(tes4, true);
        const auto shared = makeSave(mw, false);
        const auto directory = first.privateDirectory(original);
        const auto path = directory / "world.sqlite3";
        const auto slot = snapshots(directory, original, account, character, first.gameId()).at(0).mId;
        const auto snapshot = snapshotPath(directory, slot);

        const auto verifyLists = [&] {
            check(first.singlePlayerWorlds() == std::vector{ original }
                    && second.singlePlayerWorlds() == std::vector{ foreign } && first.worlds().size() == 2
                    && second.worlds().size() == 1,
                "Another game appeared in a world list");
            const auto modded = listWorlds(dir, { "morrowind.esm", "another.esp" });
            check(modded.size() == 2 && modded.front().mStatus == "ContentMismatch",
                "Changed plugins hid a same-game save");
            check(first.profiles(original).at(0).mId == character
                    && snapshots(directory, original, account, character, first.gameId()).size() == 1,
                "Lost matching profile or snapshot");
        };
        verifyLists();
        const auto reject = [&](auto attempt) { expectError("different game", attempt); };
        reject([&] { first.play({ foreign, character, {} }); });
        reject([&] { second.play({ original, character, slot }); });
        reject([&] { second.host(25565, "Start", shared); });
        reject([&] { second.host(25565, "Start", original, true, {}, "127.0.0.1", "Copy", true); });
        reject([&] { second.deleteSnapshot({ original, character, slot }); });
        reject([&] {
            WorldSession other({}, 0);
            WorldStore store({ dir, { tes4, "Start", 25565, shared } }, other);
        });
        check(!first.isConnecting() && !second.isConnecting(), "Foreign load began preparing content");

        // Even an otherwise valid slot with matching world/account/character IDs must be isolated.
        const auto swapped = SnapshotId::generate();
        const auto wrong = snapshotPath(directory, swapped);
        std::filesystem::copy_file(snapshot, wrong);
        Persistence::executeSql(*Persistence::openDatabase(wrong), "UPDATE world SET game_id='oblivion'");
        verifyLists();
        expectError("disagrees", [&] { first.play({ original, character, swapped }); });
        Persistence::executeSql(
            *Persistence::openDatabase(wrong), "UPDATE content SET filename='oblivion.esm' WHERE load_order=0");
        verifyLists();
        reject([&] { first.play({ original, character, swapped }); });
        reject([&] { first.screenshot({ original, character, swapped }); });
        reject([&] { first.deleteSnapshot({ original, character, swapped }); });
        reject(
            [&] { createSnapshot(*readSave(path), directory, account, character, "Overwrite", "Manual", swapped, 1); });

        const auto sharedPath = dir / "multiplayer" / "worlds" / shared.toString() / "world.sqlite3";
        for (const auto& file : { path, snapshot, sharedPath })
            Persistence::executeSql(
                *Persistence::openDatabase(file), "ALTER TABLE world DROP COLUMN game_id; UPDATE world SET version=6");
        const auto readBytes = [](const std::filesystem::path& file) {
            std::ifstream stream(file, std::ios::binary);
            check(stream.is_open(), "Could not read legacy save");
            return std::string(std::istreambuf_iterator<char>(stream), {});
        };
        const auto legacyWorld = readBytes(path);
        const auto legacySnapshot = readBytes(snapshot);
        verifyLists();
        reject([&] { second.singlePlayer("Start", original, {}); });
        const auto hasId = [](sqlite3& db) {
            Sqlite3::Statement result(db, Persistence::Query{ "SELECT game_id FROM world" });
            std::string id;
            if (Sqlite3::executeStep(db, result))
                Sqlite3::getRow(db, *result.mHandle, id);
            return id == "morrowind";
        };
        WorldSave resume{ dir, { mw, "Start", 25565, original } };
        resume.mOwner = account;
        resume.mRestore = PlayRequest{ original, character, slot };
        for (bool publish : { false, true })
        {
            check(readBytes(path) == legacyWorld, "Browsing or loading modified the private save");
            WorldSession restored({}, 0);
            WorldStore store(resume, restored, true);
            const auto& position = restored.identity().mPositions.at(character);
            check(hasId(store.database()) && position.mX == 11 && position.mYaw == 1.25f && position.mThirdPerson,
                "Migration lost saved pose or game identity");
            if (publish)
                store.publishPrivateSave();
            else
                resume.mRestore.reset();
        }
        check(hasId(*readSave(path)), "Private migration was not published on save");
        WorldSession hosted({}, 0);
        WorldStore migrated({ dir, { mw, "Start", 25565, shared } }, hosted);
        check(hasId(migrated.database()), "Dedicated migration did not record the game");
        check(readBytes(snapshot) == legacySnapshot, "Migration modified the legacy snapshot");
    }

    int questStage(const auto& graph)
    {
        const auto& value = graph.mWorldPages.at("OBStages/oblivion.esm:0x2466e").mData;
        return int(std::get<double>(value));
    }

    void testActorViews(const std::shared_ptr<const LuaV2::RecordCatalog>& records)
    {
        using namespace LuaV2;
        auto scripts = std::make_shared<Bundle>();
        scripts->mRecords = records;
        auto replica = std::make_shared<World>(false);
        const ObjectState initial{ .mId = "23", .mKind = Kind::Creature, .mAttributes = { { "Health", 15. } } };
        auto actor = replica->put(initial);
        Runtime client(Role::Client, scripts);
        auto& view = client.bindWorld(replica, {});
        client.withState([&](lua_State* lua) {
            using namespace LuaUtil::Binding;
            loadText(lua, R"(
                local actor = ...
                assert(actor:IsA("OblivionCreature") and actor:IsA("Creature"))
                local life = actor.Life
                assert(life.Health == 15 and life == actor.Life)
                return function(replacement)
                    assert(not actor.IsValid and actor:IsA("OblivionCreature"))
                    assert(not pcall(function() return life.Health end))
                    assert(replacement.Life ~= life and replacement.Life.Health == 32)
                end
            )", "actor lifetime");
            view.push(lua, actor);
            call(lua, 1, 1);
            replica->remove(initial.mId);
            auto replacement = initial;
            replacement.mAttributes["Health"] = 32.;
            actor = replica->put(replacement);
            view.push(lua, actor);
            call(lua, 1, 0);

            // Exercise the hot read path without making the test depend on host speed.
            const auto measure = [&](std::string_view expression) {
                loadText(lua, "local actor = ...; local life = actor.Life; local sum = 0; "
                    "for i = 1, 10000 do sum += " + std::string(expression) + " end; return sum", "actor reads");
                view.push(lua, actor);
                const auto start = std::chrono::steady_clock::now();
                call(lua, 1, 1);
                const auto elapsed = std::chrono::steady_clock::now() - start;
                check(checkNumber(lua, -1) == 320000, "Incorrect repeated actor read");
                lua_pop(lua, 1);
                return std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
            };
            for (const auto* expression : { "actor:GetAttribute('Health')", "actor.Life.Health", "life.Health" })
                std::cout << "10000 reads of " << expression << ": " << measure(expression) << " us\n";
        });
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
            << header() << group("STAT", 0, record("STAT", 3, sub("MODL", std::string("MarkerX.nif") + '\0'))
                + record("STAT", 4, sub("MODL", std::string("test.nif") + '\0')))
            << group("NPC_", 0, record("NPC_", 7, editor("Player")) + record("NPC_", 8, editor("TestActor"))
                + record("NPC_", 9, editor("ProtectedActor") + sub("ACBS", bytes(2u) + std::string(12, '\0'))))
            << group("CREA", 0, record("CREA", 11, editor("TestCreature")))
            << group("QUST", 0, record("QUST", 0x2466e, editor("Charactergen") + sub("DATA", bytes(std::uint16_t(0)))))
            << group("CELL", 0, cell + children(marker + placement(12, 3, {}, ESM4::Rec_Disabled)
                + placement(13, 4, sub("XESP", bytes(12u) + bytes(0u)))
                + placement(14, 4, sub("XESP", bytes(13u) + bytes(1u)))
                + record("ACHR", 22, sub("NAME", bytes(8u)) + sub("DATA", bytes(ESM::Position{})), ESM4::Rec_StartDead))
                + record("CELL", 15, editor("RemoteRoom") + sub("DATA", bytes(std::uint8_t(1))))
                + group(bytes(15u), 6, group(bytes(15u), 9, placement(16, 4)
                    + placement(17, 4, sub("XESP", bytes(12u) + bytes(0u)))
                    + record("ACHR", 18, sub("NAME", bytes(8u)) + sub("DATA", bytes(ESM::Position{})))
                    + record("ACHR", 19, sub("NAME", bytes(9u)) + sub("DATA", bytes(ESM::Position{})))
                    + record("ACRE", 23, sub("NAME", bytes(11u)) + sub("DATA", bytes(ESM::Position{})), ESM4::Rec_StartDead)
                    + record("ACHR", 21, sub("NAME", bytes(8u)) + sub("DATA", bytes(ESM::Position{}))))));
        const auto server = Content::prepare({ file });
        const auto client = Content::prepare({ file });
        check(server.mFingerprint == Content::fingerprint({ file })
                && server.mScripts->mRecords->sessionRules() == client.mScripts->mRecords->sessionRules()
                && client.mScripts->mRecords->sessionRules(),
            "Inconsistent policy selection");
        testActorViews(client.mScripts->mRecords);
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
        const auto unsafe = [&](Physics::Geometry geometry) {
            auto copy = std::make_shared<WorldContent>(*data);
            copy->mGeometry = std::move(geometry);
            WorldSession blocked(server.mFingerprint, DoorState{}, {}, server.mScripts, {}, copy);
            blocked.startObjects();
            SessionScripts scripts(blocked);
            expectError("Unsafe player start", [&] { blocked.prepareSpawn(scripts.movement()); });
        };
        const auto floorShape = data->mGeometry.front().mShape;
        unsafe({ { 1, floorShape, { { 0, 0, -150 } } } });
        unsafe({ data->mGeometry.front(), { 2, floorShape, { { 0, 0, 110 } } } });
        // Replace the initial quest with a plugin-authored GameMode block.
        // Its new editor ID and stage must win without any prison-specific setup.
        const auto patch = dir / "AlternateStart.esp";
        const auto word = [](unsigned n) { return bytes(static_cast<std::uint16_t>(n)); };
        const auto lifeCommand = [&](unsigned target, unsigned opcode) {
            return word(0x1c) + word(target) + word(opcode) + word(0);
        };
        const auto code = word(0x10) + word(6) + word(0) + bytes(0u)
            // SetGhost on the remote creature must survive its resurrection and first activation.
            + word(0x1c) + word(4) + word(0x10ec) + word(7) + word(1) + "n" + bytes(1u)
            + lifeCommand(2, 0x108b) + lifeCommand(2, 0x108b) + lifeCommand(3, 0x108b) + lifeCommand(4, 0x108c)
            + word(0x1039) + word(10) + word(2) + "r" + word(1) + "n" + bytes(42u) + word(0x11) + word(0);
        // Each filtered block advances exactly one stage and requests the next transaction.
        const auto itemBlock = [&](unsigned event, unsigned stage, unsigned command, unsigned filter = 2) {
            std::string block = word(0x10) + word(filter ? 11 : 8) + word(event) + bytes(0u) + word(filter ? 1 : 0);
            if (filter)
                block += "r" + word(filter);
            block += word(0x1039) + word(10) + word(2) + "r" + word(1) + "n" + bytes(stage);
            if (command)
                block += word(0x1c) + word(2) + word(0x1000 + command) + word(10) + word(2)
                    + "r" + word(3) + "n" + bytes(1u);
            return block + word(0x11) + word(0);
        };
        const auto events = itemBlock(3, 43, 238) + itemBlock(4, 44, 239) + itemBlock(5, 45, 82) + itemBlock(6, 46, 0);
        const auto bookEvents = itemBlock(3, 47, 0, 0) + itemBlock(4, 48, 0) + itemBlock(3, 49, 0, 3);
        std::string stages;
        for (unsigned stage = 42; stage <= 49; ++stage)
            stages += sub("INDX", word(stage)) + sub("QSDT", bytes(std::uint8_t(0)));
        std::ofstream(patch, std::ios::binary) << header(true, "Oblivion.esm")
            << group("CELL", 0, children(record("REFR", 10, editor("CGPlayerStartMarker") + sub("NAME", bytes(3u))
                + sub("DATA", bytes(ESM::Position{ { 64, 16, 8 }, { 0, 0, 1.f } })))))
            << group("SCPT", 0, record("SCPT", 0x1000800, editor("AlternateScript")
                + sub("SCDA", code) + sub("SCRO", bytes(0x2466eu))
                + sub("SCRO", bytes(18u)) + sub("SCRO", bytes(19u)) + sub("SCRO", bytes(23u)))
                + record("SCPT", 0x1000801, editor("InventoryEvents") + sub("SCDA", events)
                    + sub("SCRO", bytes(0x2466eu)) + sub("SCRO", bytes(0x14u)) + sub("SCRO", bytes(0x1000802u)))
                + record("SCPT", 0x1000803, editor("BookEvents") + sub("SCDA", bookEvents)
                    + sub("SCRO", bytes(0x2466eu)) + sub("SCRO", bytes(0x14u)) + sub("SCRO", bytes(19u))))
            << group("BOOK", 0, record("BOOK", 0x1000804, editor("TestBook") + sub("SCRI", bytes(0x1000803u))))
            << group("WEAP", 0, record("WEAP", 0x1000802, editor("TestWeapon") + sub("SCRI", bytes(0x1000801u))))
            << group("QUST", 0, record("QUST", 0x2466e, editor("AlternateQuest")
                + sub("SCRI", bytes(0x1000800u)) + sub("DATA", word(0)) + stages));
        const auto patched = Content::prepare({ file, patch });
        auto alternate = std::make_shared<WorldContent>(loadWorldContent(FilesList{ file, patch }, data->mCellName));
        Content::preparePlayerStart(*alternate, patched);
        check(alternate->mEntry && alternate->mEntry->pos[0] == 64 && alternate->mEntry->rot[2] == 1.f,
            "Plugin start marker did not override the master");
        alternate->mGeometry = data->mGeometry;
        auto customScriptsBundle = std::make_shared<LuaV2::Bundle>(*patched.mScripts);
        customScriptsBundle->mSources.push_back({ LuaV2::ScriptKind::Server, "services.v2.lua", R"(
            local services = Numidium.Services
            local game = Numidium.OblivionServices
            assert(game and table.isfrozen(game) and not Numidium.MorrowindServices)
            services.PlayerService.PlayerAdded:Connect(function(player)
                local actor = player.Actor
                assert(actor:IsA('OblivionActor') and actor:IsA('WorldObject') and not actor:IsA('NPC'))
                assert(actor.Skills.Acrobatics.Rank == 0 and actor.Factions:GetRank('missing') == -1)
                assert(not pcall(function() actor.Life:Damage(-1) end))
                actor.AI:EvaluatePackage()
                actor.Combat:Stop()
                actor:GetPropertyChangedSignal('ControlsDisabled'):Connect(function()
                    actor:SetAttribute('ObservedControls', actor.ControlsDisabled, true)
                end)
                actor:SetAttribute('PlayerControlsDisabled', false, true)
                actor:SetAttribute('Health', 50, true)
                actor.Life:Damage(5)
                assert(actor.Life.Health == 45 and not actor.Life.IsDead)
                actor.Life:GetPropertyChangedSignal('Health'):Connect(function()
                    actor:SetAttribute('ObservedHealth', actor.Life.Health, true)
                end)
                actor:SetAttribute('Health', 46, true)
            end)
            assert(game.OBScriptService == services.OBScriptService)
            assert(not services.SimulationService.SetPackage and not services.MorrowindActorService)
            assert(services.ActorMovementService.AirborneStep == services.SimulationService.AirborneStep)
            local references = services.ReferenceService
            assert(references and not references:Resolve("missing"))
            assert(references:Resolve("18").Dead == false and references:Resolve("23").Dead)
            assert(references:Resolve("22").Dead and references:Resolve("10").Dead == nil)
            assert(not references:SetActorLife("10", true, 0) and not references:SetActorLife("18", true, 10))
            assert(not references:SetEnabled("missing", true) and not references:SetEnabled("0012", true))
            assert(references:Resolve("13").Disabled and not references:Resolve("14").Disabled)
            assert(not references:SetEnabled("13", true))
            assert(references:SetEnabled("12", true))
            assert(not references:Resolve("13").Disabled and references:Resolve("14").Disabled)
            assert(references:SetEnabled("12", false) and references:Resolve("13").Disabled)
            local marker = references:Resolve("10")
            assert(marker and table.isfrozen(marker) and marker.RecordId == "oblivion.esm:0x3")
            assert(marker.CellId == "cell:ImperialDungeon01" and marker.Position.X == 64)
            assert(services.NavigationService.HasLinkedPoints and services.ContactService.GetActorsInTrigger)
            assert(services.ProjectileService and not services.InteractionService)
            assert(services.PersistenceService.RequestAutosave == services.SimulationService.RequestAutosave)
        )" });
        WorldSession custom(patched.mFingerprint, DoorState{}, {}, customScriptsBundle, {}, alternate);
        custom.startObjects();
        SessionScripts customScripts(custom);
        check(custom.setPlacementEnabled(16, false) && !custom.graph()->find("16")
                && custom.graph()->lookupReference("16", {})->mDisabled, "Unloaded change streamed its cell");
        custom.prepareSpawn(customScripts.movement());
        const auto* customPlayer = custom.createCharacter(AccountId::generate(), "Visitor");
        custom.addPlayer(*customPlayer);
        customScripts.dispatchWorldEvents();
        check(questStage(*custom.graph()) == 42, "Plugin quest script did not control new-game progression");

        const auto life = [&](const char* id) { return custom.graph()->lookupReference(id, {})->mActorLife.value(); };
        check(!custom.graph()->find("18") && life("18").mDead && !life("21").mDead,
            "KillActor must affect only the targeted unloaded placement");
        check(!life("19").mDead && life("19").mHealth == 1 && life("19").mRecoverAt,
            "Essential actor should recover instead of dying");
        check(!life("23").mDead && life("23").mHealth > 0, "ResurrectActor did not revive a remote creature");
        check(std::get<double>(custom.graph()->mWorldPages.at("OBDeathCounts/oblivion.esm:0x8").mData) == 1,
            "Repeated kill counted twice or an authored corpse was counted");
        check(custom.loadCellObjects("cell:RemoteRoom"), "Failed to load remote room");
        const auto disabled = [&](const char* id) {
            const auto node = custom.graph()->find(id);
            return node && node->mState.mAttributes.contains("Disabled");
        };
        check(disabled("16") && disabled("17"), "Unloaded changes missing on first load");
        check(custom.setPlacementEnabled(12, true) && !disabled("13") && disabled("14") && !disabled("17"),
            "Cross-cell enable parent failed to update resident children");
        check(custom.graph()->find("18")->mState.mAttributes.contains("Dead")
                && custom.graph()->find("19")->mState.mAttributes.contains("KnockedDown")
                && !custom.graph()->find("23")->mState.mAttributes.contains("Dead")
                && custom.graph()->mPendingActorLife.empty(), "Remote actor state did not transfer on first load");
        const auto owner = "actor:" + std::to_string(customPlayer->mActor.mId);
        const std::string weapon = "record:alternatestart.esp:0x802";
        check(custom.inventory().execute(owner, { LuaV2::InventoryAction::Create, weapon, {}, {}, 1 }, true),
            "Plugin weapon grant failed");
        for (int stage = 43; stage <= 46; ++stage)
        {
            customScripts.dispatchWorldEvents();
            check(questStage(*custom.graph()) == stage, "Inventory event did not reach stage " + std::to_string(stage));
        }
        const std::string book = "record:alternatestart.esp:0x804";
        check(custom.inventory().execute(owner, { LuaV2::InventoryAction::Create, book, {}, {}, 2 }, true),
            "Plugin book grant failed");
        customScripts.dispatchWorldEvents();
        check(questStage(*custom.graph()) == 47, "Unfiltered OnAdd failed or unrelated receiver matched");
        const auto found = std::ranges::find_if(custom.graph()->objects(), [&](const auto& pair) {
            return pair.second->mState.mRecord == book && pair.second->mState.mParent == "inventory:" + owner;
        });
        check(found != custom.graph()->objects().end(), "Missing scripted book");
        const auto stack = found->second;
        LuaV2::InventoryRequest use{ LuaV2::InventoryAction::Use, stack->mState.mId, {}, {}, 1, stack->mState.mRevision };
        ++use.mRevision;
        check(!custom.inventory().execute(owner, use, false), "Stale use was accepted");
        customScripts.dispatchWorldEvents();
        check(questStage(*custom.graph()) == 47, "Rejected use fired OnEquip");
        --use.mRevision;
        check(custom.inventory().execute(owner, use, false), "Scripted book use failed");
        customScripts.dispatchWorldEvents();
        check(questStage(*custom.graph()) == 48 && stack->mState.mRevision == use.mRevision
                && stack->mState.mStack->mCount == 2 && stack->mState.mStack->mSlot.empty(),
            "Slotless OnEquip failed or changed the stack");
        check(custom.inventory().execute("19", { LuaV2::InventoryAction::Create, book, {}, {}, 1 }, true),
            "NPC book grant failed");
        customScripts.dispatchWorldEvents();
        check(questStage(*custom.graph()) == 49, "OnAdd did not match the named recipient");
        const auto npcBook = std::ranges::find_if(custom.graph()->objects(), [&](const auto& pair) {
            return pair.second->mState.mRecord == book && pair.second->mState.mParent == "inventory:19";
        });
        check(npcBook != custom.graph()->objects().end(), "Missing NPC book");
        use.mTarget = npcBook->second->mState.mId;
        use.mRevision = npcBook->second->mState.mRevision;
        check(!custom.inventory().execute("19", use, true), "Player-only OnEquip allowed an NPC use");
        // The first active cell scan requires a player outside character creation.
        custom.graph()->setAttribute(custom.graph()->find(owner), "RaceMenu", std::nullopt, true);
        custom.graph()->setAttribute(custom.graph()->find(owner), "CharacterName", std::string("Visitor"), true);
        custom.graph()->mActiveCells.insert("cell:RemoteRoom");
        custom.graph()->mSimulate(1.0 / 60);
        check(custom.graph()->find("23")->mState.mAttributes.contains("Ghost")
                && !custom.graph()->find("18")->mState.mAttributes.contains("Ghost"),
            "Actor flags did not follow the targeted creature across cell activation");
        check(custom.graph()->find(owner)->mState.mAttributes.at("ObservedHealth") == LuaV2::Value(46.)
                && custom.graph()->find(owner)->mState.mAttributes.contains("ObservedControls"),
            "Typed actor action or property notification failed");
        check(!custom.graph()->equipped(owner, "CarriedRight"), "Removed inventory item remained equipped");

        verifyRoster(session);
        Transport transport;
        WorldSave save{ dir, { { file }, data->mCellName } };
        testSharedStart(transport, session, client, save);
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

    using Trace = std::vector<Physics::Point>;

    constexpr LuaV2::Movement approach{ .mForward = 1, .mRun = true, .mYaw = -std::numbers::pi_v<float> / 2 };

    Trace approachGate(Network::Transport& transport, const Network::WorldSession& session,
        const Network::Content::Manifest& clientContent, bool singlePlayer)
    {
        using namespace Network;
        return withConnection(
            transport, session, clientContent, singlePlayer, {}, [&](Server& server, Client& client, const auto& wait) {
                Trace trace;
                const auto assignment = client.assignment().value();
                const auto graph = client.world();
                SessionScripts replica(clientContent.mScripts, assignment.mWorld, assignment.mCharacter, nullptr,
                    singlePlayer ? SessionMode::Private : SessionMode::Multiplayer, graph);
                const auto actor = graph->find("actor:" + std::to_string(assignment.mActor));
                finishCreation(server, client, wait, singlePlayer);
                check(actor && actor->mState.mPosition.mX == 568, "Did not replicate the prison start");
                for (unsigned i = 1; i <= 90; ++i)
                {
                    if (singlePlayer)
                        server.advanceLocal(movementSeconds, approach, 0, false);
                    else
                        client.send(makeMovement({ i, approach }));
                    // Keep each burst inside the authoritative input queue.
                    if (i % (3 * stepsPerSnapshot) == 0)
                    {
                        wait([&] { return actor->mState.mRevision == i; });
                        trace.push_back(actor->mState.mPosition);
                    }
                }
                const auto chains = graph->find(std::to_string(0x85a45));
                check(chains && chains->mState.mRigidBodies.size() == 28, "Missing replicated link poses");
                for (unsigned id : { 0x1fc18, 0x1fc19, 0x1fc0f, 0x1fc10, 0x1fc11, 0x1fc12 })
                {
                    const auto prop = graph->find(std::to_string(id));
                    check(prop && prop->mState.mRigidBodies.size() == 1
                            && prop->mState.mPosition == prop->mState.mRigidBodies.front().mPose.mPosition
                            && prop->mState.mPosition.mZ > -135,
                        "Loose object did not replicate or escaped the floor");
                }
                check(trace.back().mX > 359 && trace.back().mX < 365 && actor->mState.mGrounded,
                    "Network player failed to stop at the gate");
                return trace;
            });
    }

    Trace replay(Network::WorldSession session, Network::SessionMode mode, bool stairs)
    {
        using namespace Network;
        session.startObjects();
        SessionScripts scripts(session, mode);
        session.prepareSpawn(scripts.movement());
        const auto* player = session.createCharacter(AccountId::generate(), "Prisoner");
        check(player && player->mActor.mYaw == session.worldContent()->mEntry->rot[2], "Spawn heading changed");
        session.addPlayer(*player);
        finishCreation(session, scripts, player->mActor.mId);
        const auto actor = session.graph()->find("actor:" + std::to_string(player->mActor.mId));
        const auto& state = actor->mState;
        const auto& cast = session.graph()->mCast;
        Trace trace;
        const auto move = [&](int count, LuaV2::Movement input) {
            for (int i = 0; i < count; ++i)
            {
                const auto sequence = static_cast<std::uint32_t>(trace.size() + 1);
                session.stepKinematics(movementSeconds);
                session.stepPlayer(
                    player->mActor.mId, MovementIntent{ sequence, input }, scripts.movement(), movementSeconds);
                scripts.step(movementSeconds);
                check(state.mRevision == sequence && state.mRotation.mZ == input.mYaw, "Lost input or facing");
                check(state.mPosition.mZ > -135 && state.mPosition.mZ < 360, "Escaped the prison floor");
                trace.push_back(state.mPosition);
            }
        };
        if (stairs)
        {
            move(1, {});
            const auto start = state.mPosition;
            const auto step = cast({ { start.mX, start.mY, 260 }, { start.mX, start.mY, 120 } });
            check(step && step->mBodyId == 0x32b45 && state.mGrounded, "Missing stair support");
            move(165, { .mForward = 1 });
            const auto end = state.mPosition;
            std::cout << "Stairs " << start.mY << " " << start.mZ << " -> " << end.mY << " " << end.mZ << '\n';
            check(
                end.mY - start.mY > 280 && end.mZ - start.mZ > 120 && state.mGrounded, "Could not climb prison stairs");
            return trace;
        }

        check(state.mPosition.mX == 568 && state.mPosition.mY == -54, "Prison marker XY changed");
        move(5, {});
        check(state.mGrounded && std::abs(state.mPosition.mZ + 102) < 2, "Missing support at prison marker");
        const auto floor = cast({ { 568, -54, -80 }, { 568, -54, -140 } });
        check(floor && floor->mBodyId == 0x1fc04 && floor->mNormal.mZ > 0.7f, "Wrong prison floor or winding");

        move(80, approach);
        const auto atGate = state.mPosition;
        const float eyes = atGate.mZ + session.graph()->mCharacterSettings.mEyeHeight;
        const auto barrier = cast({ { atGate.mX, atGate.mY, eyes }, { 300, atGate.mY, eyes } });
        check(barrier && barrier->mBodyId == 0x1fc44
                && std::abs(atGate.mX - barrier->mPosition.mX - state.mBounds.mRadius) < 1,
            "Player did not stop at the locked gate");
        move(20, approach);
        check(std::abs(state.mPosition.mX - atGate.mX) < 1 && state.mGrounded, "Gate allowed continued movement");
        // Approach the middle of the wall without running all the way into the corner.
        for (int tick = 0; tick < 120 && state.mPosition.mX < atGate.mX + 290; ++tick)
            move(1, { .mRight = 1, .mRun = true });
        move(110, { .mForward = 1, .mRun = true });
        const auto atWall = state.mPosition;
        move(60, { .mForward = 1, .mRight = 1, .mRun = true });
        check(state.mPosition.mX - atWall.mX > 90 && std::abs(state.mPosition.mY - atWall.mY) < 4 && state.mGrounded,
            "Did not slide along the wall");
        move(60, {});
        check(state.mGrounded && state.mPosition.mZ > -120, "Lost ground after stopping");
        return trace;
    }

    // These tests stage the first player away from the prison start. Override the authored
    // MoveTo destination as well as the initial roster pose.
    void stageStart(WorldContent& content, const Network::WorldPosition& pose)
    {
        auto cell = std::make_shared<Tes4Cell>(*content.mTes4);
        for (auto& item : cell->mReferences)
            if (item.mReference.mEditorId == "CGPlayerStartMarker")
            {
                auto& point = item.mReference.mPos.pos;
                point[0] = static_cast<float>(pose.mX);
                point[1] = static_cast<float>(pose.mY);
                point[2] = static_cast<float>(pose.mZ);
                content.mTes4 = std::move(cell);
                return;
            }
        throw std::runtime_error("Missing player start marker");
    }

    Network::WorldSession stairStart(const Network::WorldSession& session)
    {
        auto content = std::make_shared<WorldContent>(*session.worldContent());
        content->mEntry = ESM::Position{ { -486, 450, 186 }, {} };
        stageStart(*content, { -486, 450, 186, "cell:ImperialDungeon01" });
        return Network::WorldSession(session.fingerprint(), session.door(), {}, session.scripts(), {}, content);
    }

    void testPrisonDynamics(Network::WorldSession session, Network::WorldSession restored)
    {
        using namespace Network;
        auto db = Persistence::openDatabase(":memory:");
        Persistence::Store store(*db);
        store.createSchema();
        session.startObjects();
        restoreInventories(store, session);
        SessionScripts scripts(session);
        session.prepareSpawn(scripts.movement());
        const auto& graph = *session.graph();
        const auto& geometry = session.worldContent()->mGeometry;
        const auto& chains = *std::ranges::find(geometry, 0x85a45, &Physics::Body::mId);
        const auto* player = session.createCharacter(AccountId::generate(), "Prisoner");
        session.addPlayer(*player);
        finishCreation(session, scripts, player->mActor.mId);
        const auto actor = graph.find("actor:" + std::to_string(player->mActor.mId));
        for (int i = 0; i < 180; ++i)
            session.stepDynamics(movementSeconds);
        const auto links = graph.find(std::to_string(chains.mId));
        check(links && links->mState.mRigidBodies.size() == 28, "Missing server chain links");
        const auto pivot = [&](const Resource::SwingJoint::End& end) {
            const auto& part = *std::ranges::find(chains.mShape->mParts, end.mBody, &Resource::RigidPart::mBody);
            const auto& poses = links->mState.mRigidBodies;
            const auto found = std::ranges::find(poses, part.mNode, &Physics::RigidState::mNode);
            const auto& pose = found == poses.end() ? chains.mTransform : found->mPose;
            const auto& q = pose.mRotation;
            const auto& [x, y, z] = pose.mPosition;
            const auto local = glm::vec3(part.mFrame * glm::vec4(end.mPivot, 1.f)) * chains.mScale;
            return glm::vec3(x, y, z) + glm::quat(q[3], q[0], q[1], q[2]) * local;
        };
        const auto* lowest = &chains.mShape->mJoints.front().mA;
        auto bottom = pivot(*lowest);
        float gap = 0;
        for (const auto& joint : chains.mShape->mJoints)
        {
            auto p = pivot(joint.mA);
            if (p.z < bottom.z)
            {
                lowest = &joint.mA;
                bottom = p;
            }
            gap = std::max(gap, glm::distance(p, pivot(joint.mB)));
        }
        check(gap < 2, "Chain separated during settling");
        const auto feet = actor->mState.mPosition;
        const LuaV2::Movement run{
            .mForward = 1, .mRun = true, .mYaw = std::atan2(bottom.x - feet.mX, bottom.y - feet.mY)
        };
        float displacement = 0;
        for (unsigned i = 1; i <= 45; ++i)
        {
            session.stepPlayer(player->mActor.mId, MovementIntent{ i, run }, scripts.movement(), movementSeconds);
            session.stepDynamics(movementSeconds);
            for (const auto& joint : chains.mShape->mJoints)
                gap = std::max(gap, glm::distance(pivot(joint.mA), pivot(joint.mB)));
            displacement = std::max(displacement, glm::distance(pivot(*lowest), bottom));
        }
        std::cout << "Chain travel " << displacement << ", maximum joint gap " << gap << '\n';
        check(displacement > 5 && gap < 4 && actor->mState.mPosition.mY > bottom.y, "Chain contact failed");

        // Isolate actor contact with the tabletop and floor props from the approach path.
        for (unsigned id : { 0x1fc18, 0x1fc0f })
        {
            const auto node = graph.find(std::to_string(id));
            check(node && node->mState.mRigidBodies.size() == 1, "Missing movable prop");
            const auto start = node->mState.mPosition;
            for (int i = -20; i <= 15; ++i)
            {
                actor->mState.mPosition = { start.mX + i * 3, start.mY, -108 };
                session.stepDynamics(movementSeconds);
            }
            const auto end = node->mState.mPosition;
            check(std::hypot(end.mX - start.mX, end.mY - start.mY) > 8, "Loose object did not move");
        }
        const auto propId = std::to_string(0x1fc0f);
        const auto moved = graph.find(propId)->mState.mPosition;
        writeSimulation(store, session);
        restored.startObjects();
        restoreInventories(store, restored);
        const auto snapshot = restored.graph()->lookupReference(propId, {});
        check(snapshot && snapshot->mPosition == moved, "Reference query ignored the SQLite pose");
        const auto saved = restored.graph()->find(links->mState.mId);
        check(saved && saved->mState.mRigidBodies == links->mState.mRigidBodies, "SQLite lost rigid body state");
        SessionScripts resumed(restored);
        restored.prepareSpawn(resumed.movement());
        restored.stepDynamics(movementSeconds);
        check(saved->mState.mRigidBodies.size() == 28, "Restored assembly disappeared");
        const auto before = saved->mState.mRigidBodies;
        const auto last = restored.graph()->find(propId)->mState.mPosition;
        restored.graph()->mUpdateRegions();
        const auto dormant = restored.graph()->lookupReference(propId, {});
        check(dormant && !dormant->mActive && dormant->mPosition == last && !restored.graph()->find(propId),
            "Dormant lookup reset the moved prop or reactivated its cell");
        check(!restored.graph()->find(saved->mState.mId), "Unoccupied cell stayed active");
        restored.prepareSpawn(resumed.movement());
        const auto reloaded = restored.graph()->find(saved->mState.mId);
        check(reloaded && reloaded->mState.mRigidBodies == before, "Dormant assembly lost its pose");
    }

    void testLateJoin(Network::Transport& transport, const Network::WorldSession& session,
        const Network::Content::Manifest& clientContent)
    {
        using namespace Network;
        // Exercise paired late-join snapshots independently of the stock NPC-only switch script.
        const auto account = AccountId::generate();
        const auto character = CharacterId::generate();
        auto content = std::make_shared<WorldContent>(*session.worldContent());
        content->mActivators.at(0x4e90d).mAttributes.erase("Scripted");
        content->mActivators.at(0x4e90d).mAttributes["DefaultAction"] = std::string("Open");
        content->mMechanisms.at(0x4e90d).mLinked = "oblivion.esm:0x1fc41";
        WorldIdentity identity;
        identity.mCharacters[account].push_back({ character, "Escort" });
        identity.mPositions[character] = { 894, 130, -126, "cell:ImperialDungeon01" };
        stageStart(*content, identity.mPositions.at(character));
        WorldSession world(session.fingerprint(), session.door(), std::move(identity), session.scripts(), {}, content);
        withConnection(
            transport, std::move(world), clientContent, false, {},
            [&](Server& server, Client& escort, const auto& wait) {
                finishCreation(server, escort, wait);
                const auto trigger = std::to_string(0x4e90d);
                const auto wall = std::to_string(0x1fc41);
                check(escort.requestActivation(trigger, { 0, Physics::Point{ 814, 130, -14 } }),
                    "Missing escort request");
                std::optional<ActivationResult> result;
                wait([&] {
                    result = escort.takeActivationResult();
                    return result.has_value();
                });
                check(result->mDecision == LuaV2::ActivationDecision::Standard,
                    "Escort could not open passage: " + std::string(LuaV2::failureName(result->mFailure)));
                const auto begin = std::chrono::steady_clock::now();
                wait([&] {
                    return std::chrono::steady_clock::now() - begin > std::chrono::milliseconds(250)
                        && escort.world()->find(wall)->mState.mMotion.has_value();
                });
                Client late(transport, server.port(), makeHello(clientContent.mFingerprint, AccountId::generate()));
                late.world()->mRecords = clientContent.mScripts->mRecords;
                wait([&] {
                    late.poll();
                    return late.connected() && escort.actors().size() == 2;
                });
                const auto& motion = late.world()->find(wall)->mState.mMotion;
                check(motion && motion->mFrom > 0 && motion->mFrom < 1
                        && late.world()->find(trigger)->mState.mMotion == motion
                        && late.world()->find(wall)->mState.mRevision == escort.world()->find(wall)->mState.mRevision,
                    "Late join restarted or split the linked motion");
            },
            account);
    }

    void testConnectedTravel(Network::Transport& transport, const Network::WorldSession& session,
        const Network::Content::Manifest& clientContent, Network::WorldSave save)
    {
        using namespace Network;
        const auto account = AccountId::generate();
        const auto character = CharacterId::generate();
        auto content = std::make_shared<WorldContent>(*session.worldContent());
        content->mDoors.at(0x26c11).mAttributes["Locked"] = false;
        WorldIdentity identity;
        identity.mCharacters[account].push_back({ character, "Traveler" });
        identity.mPositions[character] = { 3, 3741, -826, "cell:ImperialDungeon01" };
        stageStart(*content, identity.mPositions.at(character));
        const auto spectator = AccountId::generate();
        WorldSession world(session.fingerprint(), session.door(), std::move(identity), session.scripts(),
            session.saveFingerprint(), content);
        withConnection(
            transport, std::move(world), clientContent, false, save,
            [&](Server& server, Client& traveler, const auto& wait) {
                finishCreation(server, traveler, wait);
                save.mConfig.mWorldId = server.worldId();
                Client observer(transport, server.port(), makeHello(clientContent.mFingerprint, spectator));
                observer.world()->mRecords = clientContent.mScripts->mRecords;
                wait([&] {
                    observer.poll();
                    return observer.connected() && traveler.actors().size() == 2;
                });
                const auto local = traveler.assignment()->mActor;
                const auto watching = observer.assignment()->mActor;
                const auto origin = observer.actors().at(watching);
                const auto move = [&](unsigned door, unsigned nextDoor, std::string cell, unsigned sequence) {
                    check(traveler.requestActivation(std::to_string(door)) && traveler.travelPending(),
                        "No travel intent");
                    wait([&] {
                        observer.poll();
                        return !traveler.travelPending();
                    });
                    const auto result = traveler.takeActivationResult();
                    const auto& replica = *traveler.world();
                    check(result && result->mDecision == LuaV2::ActivationDecision::Standard
                            && replica.mActiveCells == std::set<std::string>{ cell }
                            && replica.find("actor:" + std::to_string(local))->mState.mParent == cell
                            && traveler.actors().at(local).mTravelSequence == sequence
                            && replica.find(std::to_string(nextDoor)) && !replica.find(std::to_string(door)),
                        "Travel finished before destination snapshot or retained the source door");
                    const auto& other = observer.actors().at(watching);
                    check(other.mX == origin.mX && other.mY == origin.mY && other.mTravelSequence == 0
                            && observer.world()->mActiveCells.contains("cell:ImperialDungeon01"),
                        "Observer followed the traveler");
                };
                move(0x26c11, 0x225f4, "cell:ImperialDungeon02", 1);
                move(0x225f4, 0x26c11, "cell:ImperialDungeon01", 2);
                wait([&] {
                    observer.poll();
                    return traveler.actors().size() == 2 && observer.actors().size() == 2;
                });
                move(0x26c11, 0x225f4, "cell:ImperialDungeon02", 3);
            },
            account);

        // A fresh server must send the saved destination as the first scene.
        withConnection(
            transport, session, clientContent, false, save,
            [&](Server& server, Client& traveler, const auto& wait) {
                check(traveler.assignment()->mCharacter == character
                        && traveler.world()->mActiveCells == std::set<std::string>{ "cell:ImperialDungeon02" }
                        && traveler.world()->find(std::to_string(0x225f4)),
                    "Restart returned traveler to prison start");
                Client observer(transport, server.port(), makeHello(clientContent.mFingerprint, spectator));
                observer.world()->mRecords = clientContent.mScripts->mRecords;
                wait([&] {
                    observer.poll();
                    return observer.connected();
                });
                check(observer.world()->mActiveCells == std::set<std::string>{ "cell:ImperialDungeon01" }
                        && observer.world()->find(std::to_string(0x26c11))->mState.mAttributes.at("Locked")
                            == LuaV2::Value(false),
                    "Observer followed the traveler or lost the unlocked door after restart");
            },
            account);
    }

    void verifyPrison(
        const Network::WorldSession& dedicated, const Network::WorldSession& embedded, Network::WorldSave save)
    {
        using namespace Network;
        const auto& a = dedicated.worldContent()->mGeometry;
        const auto& b = embedded.worldContent()->mGeometry;
        check(dedicated.fingerprint() == embedded.fingerprint() && a.size() == b.size(), "Different VFS results");
        for (std::size_t i = 0; i < a.size(); ++i)
            check(a[i].mId == b[i].mId && a[i].mShape->mFileHash == b[i].mShape->mFileHash
                    && a[i].mShape->mChildren.size() == b[i].mShape->mChildren.size(),
                "Collision inventory mismatch");
        const auto body = [&](unsigned id) -> const Physics::Body& {
            const auto it = std::ranges::find(a, id, &Physics::Body::mId);
            check(it != a.end(), "Missing prison collision body " + std::to_string(id));
            return *it;
        };
        const auto& chains = *body(0x85a45).mShape;
        check(chains.mParts.size() == 32 && chains.mJoints.size() == 28
                && std::ranges::count(chains.mParts, true, &Resource::RigidPart::mMovable) == 28,
            "Prison chain anchors or constraints missing");
        const auto& collapse = dedicated.worldContent()->mSequences.at(0x3e31c).at("Unequip");
        check(collapse.mTrack && body(0x3e31c).mTrack && collapse.mSeconds == 1.f
                && collapse.mTrack(0).size() == 13 && collapse.mTrack(0) != collapse.mTrack(1),
            "Missing animated loose brick collision");
        const auto& gate = body(0x1fc44);
        check(gate.mTrack && gate.mReturnTrack, "Gate has no independent open and close tracks");
        const auto& mechanism = dedicated.worldContent()->mMechanisms.at(0x1fc44);
        const auto hasSound = [](const auto& key) { return key.second.starts_with("sound:"); };
        check(std::ranges::any_of(mechanism.mEvents, hasSound)
                && std::ranges::any_of(mechanism.mReverseEvents, hasSound),
            "Missing embedded door sounds");
        const auto leaves = gate.mTrack(1);
        check(leaves.size() == 2 && leaves[0].mPose != leaves[1].mPose, "Gate leaves moved as a single body");
        const auto& wall = body(0x1fc41);
        check(gate.mLayer == Physics::Layer::Door && gate.mShape->mChildren.size() == 2
                && std::ranges::all_of(gate.mShape->mChildren,
                    [](const auto& child) { return std::holds_alternative<Resource::ConvexHull>(child.mShape); }),
            "Missing gate hulls");
        check(wall.mShape->mChildren.size() == 2
                && std::ranges::all_of(wall.mShape->mChildren,
                    [](const auto& child) { return std::holds_alternative<Physics::Box>(child.mShape); }),
            "Missing secret wall boxes");
        check(std::ranges::find(a, 0x97a3b, &Physics::Body::mId) == a.end(), "Solid trigger zone");
        testPrisonDynamics(dedicated, embedded);
        Transport transport;
        const Content::Manifest client{ embedded.fingerprint(), embedded.scripts() };
        testLateJoin(transport, dedicated, client);
        testConnectedTravel(transport, dedicated, client, save);
        const auto localGate = approachGate(transport, embedded, client, true);
        const auto remoteGate = approachGate(transport, dedicated, client, false);
        for (std::size_t i = 0; i < localGate.size(); ++i)
            check(std::hypot(localGate[i].mX - remoteGate[i].mX, localGate[i].mY - remoteGate[i].mY,
                      localGate[i].mZ - remoteGate[i].mZ)
                    < 0.01f,
                "Replicated gate approach drifted at snapshot " + std::to_string(i + 1));
        for (bool stairs : { false, true })
        {
            const auto local = replay(stairs ? stairStart(embedded) : embedded, SessionMode::Private, stairs);
            const auto remote = replay(stairs ? stairStart(dedicated) : dedicated, SessionMode::Multiplayer, stairs);
            check(local.size() == remote.size(), "Unequal trace sizes");
            for (std::size_t i = 0; i < local.size(); ++i)
                check(std::hypot(local[i].mX - remote[i].mX, local[i].mY - remote[i].mY, local[i].mZ - remote[i].mZ)
                        < 0.001f,
                    "Prison trace drift at tick " + std::to_string(i + 1));
        }
    }

    void testMovementSpeeds()
    {
        LuaV2::Runtime runtime(LuaV2::Role::Server, std::make_shared<LuaV2::Bundle>());
        runtime.withState([](lua_State* lua) {
            using namespace LuaUtil::Binding;
            loadText(lua, R"(
                local session = ...
                local movement, skills = session.Movement, session.Skills
                local mastery = skills.Mastery
                assert(#skills.Names == 21)
                for index, rank in {mastery.Novice, mastery.Apprentice, mastery.Journeyman, mastery.Expert, mastery.Master} do
                    local minimum = (index - 1) * 25
                    assert(mastery.GetRank(minimum) == rank and mastery.GetRank(minimum + 24) == rank)
                end
                assert(mastery.GetRank(-1) == mastery.Novice and mastery.GetRank(150) == mastery.Master)
                local boosted = {Blade = 74, BladeModifier = 10}
                assert(skills.GetLevel(boosted, 'Blade') == 84)
                assert(skills.GetBaseLevel({Record = {Blade = 45}}, 'Blade') == 45)
                assert(skills.GetLevel({Blade = 5, BladeModifier = -10}, 'Blade') == 0)
                assert(not skills.HasRank(boosted, 'Blade', mastery.Expert))
                assert(mastery.GetMessage({ExpertMessage = 'test'}, mastery.Expert) == 'test')
                local function speed(actor, run, sneak, drawn, settings)
                    local _, velocity = movement(settings or {})
                    local input = {Forward = 1, Right = 0, Run = run, Sneak = sneak,
                        Stance = if drawn then 'Weapon' else 'Nothing'}
                    local _, y = velocity(input, 1/60, {Z = 0}, actor, true, false)
                    return y
                end
                local function near(a, b)
                    assert(math.abs(a - b) < 0.0001, tostring(a) .. ' expected ' .. tostring(b))
                end
                local actor = {Speed = 50, Athletics = 50}
                near(speed(actor), 121)
                near(speed(actor, true), 423.5)
                near(speed(actor, true, true, true), 231)
                actor.WaterLevel = 100
                near(speed(actor), 121 * 0.51)
                near(speed(actor, true), 121 * 0.55)
                actor.WaterLevel = nil
                actor.Equipment = {Body = {Armor = true, HeavyArmor = true, Weight = 60},
                    Feet = {Armor = true, Weight = 20}, Amulet = {Slots = 256, Weight = 0.5},
                    Quiver = {Weight = 100}}
                actor.HeavyArmor, actor.LightArmor = 74, 74
                near(speed(actor), 121 * (1 - 0.3 * 80.5 / 150))
                actor.HeavyArmor, actor.LightArmor = 75, 75
                near(speed(actor), 121 * (1 - 0.3 * 30.5 / 150))
                near(speed(actor, false, false, false,
                    {fperkheavyarmorexpertspeedmult = 0.25, fperklightarmorexpertspeedmult = 0.5}),
                    121 * (1 - 0.3 * 25.5 / 150))
                actor.HeavyArmor = 100
                actor.Equipment.Hand = {WeaponType = 0, Weight = 10}
                near(speed(actor), 121 * (1 - 0.4 * 10.5 / 150))
                actor.Equipment.Hand.Weight = 250
                near(speed(actor, false, false, true), 66)
                actor.Encumbrance = 1.01
                near(speed(actor, true), 0)
                near(speed({Creature = true, Speed = 50}), 152.5)
                near(speed({Speed = 125}, false, false, true), 140)
                near(speed({Speed = 50, Athletics = 25}, true, false, true,
                    {fmovecharwalkmin = 50, fmovecharwalkmax = 150, fmoverunmult = 2,
                        fmoverunathleticsmult = 2}), 250)
            )", "movement-formulas");
            const auto* rules = LuaV2::sessionRulesFor(ESM::GameFormat::TES4);
            loadText(lua, rules->mSource, rules->mPath.c_str());
            call(lua, 0, 1);
            call(lua, 1, 0);

            loadText(lua, R"(
                local policy = ...
                for _, clips in {policy.Poses, policy.ViewPoses} do
                    local pose = policy.SelectPose
                    assert(pose('Weapon', false, -1, '', false, clips) == 'handtohandequip')
                    assert(pose('Weapon', false, -1, 'handtohandidle', false, clips, 1) == 'handtohandattackright')
                    assert(pose('Weapon', false, -1, 'handtohandattackright', true, clips, 2) == 'handtohandattackleft')
                    assert(pose('Weapon', false, 2, 'onehandidle', false, clips, 1) == 'onehandattackright')
                    assert(pose('Nothing', false, 2, 'onehandattackright', false, clips) == 'onehandattackright')
                    assert(pose('Weapon', false, 2, 'onehandattackright', false, clips, nil, true) == nil)
                end
                local function touchdown(previous, speed, run, view, clips)
                    return policy.SelectMotion(speed, 0, previous, run, 1, 0, false, true, 0, 0, false,
                        clips, 'Weapon', -1, view)
                end
                for _, previous in {'Jump', 'Fall:handtohand', 'Land:handtohand'} do
                    assert(touchdown(previous, 90, false, false, policy.Motions) == 'Walkforward')
                    assert(touchdown(previous, 250, true, false, policy.Motions) == 'Runforward')
                    assert(touchdown(previous, 0, true, false, policy.Motions) == 'Land:handtohand')
                    assert(touchdown(previous, 90, false, true, policy.ViewMotions) == 'Idle')
                    assert(touchdown(previous, 0, false, true, policy.ViewMotions) == 'Land:handtohand')
                end
                local function creature()
                    return {Model = 'creatures/rat/skeleton.nif', BaseScale = 1, Parts = {'rat.nif'}}
                end
                local outfit = policy.Resolve('rat', 'placed', creature, {}, false, {})
                local rig = outfit.ActorRig
                assert(touchdown('Fall', 90, false, false, rig.Motions) == 'Land:creature')
                assert(rig.Skeleton == 'creatures/rat/skeleton.nif')
                assert(rig.Poses.handtohandattackpower == 'creatures/rat/handtohandattackpower.kf')
                for _, running in {false, true} do
                    for _, stance in {'Nothing', 'Weapon'} do
                        local motion, driven, cycle, priority = policy.SelectMotion(90, 0, 'Idle', running, 1, 0,
                            false, true, 0, 0, false, rig.Motions, stance, -1, false)
                        local prefix = if stance == 'Weapon' then 'handtohand' else ''
                        local file = if running then 'fastforward.kf' else 'forward.kf'
                        assert(rig.Motions[motion] == 'creatures/rat/' .. prefix .. file and driven and cycle)
                        assert(stance ~= 'Weapon' or priority > 1)
                    end
                end
                local rat = {handtohandattackpower = true}
                local action, loop, _, mask = policy.SelectPose('Weapon', false, -1, '', true, rat, 1)
                assert(action == 'handtohandattackpower' and not loop and mask == 'Full')
                for _, done in {false, true} do
                    local motion, _, cycle = policy.SelectMotion(0, 0, 'DeathIdle', false, 0, 0, false, true,
                        0, 0, done, {DeathIdle = true}, 'Nothing', -1, false, nil, true)
                    assert(motion == 'DeathIdle' and not cycle)
                end
            )", "combat-poses");
            loadText(lua, rules->mActorModels, "actor-models");
            call(lua, 0, 1);
            call(lua, 1, 0);
        });
    }

    void testJump(Network::WorldSession session)
    {
        using namespace Network;
        session.startObjects();
        SessionScripts scripts(session);
        session.prepareSpawn(scripts.movement());
        const auto* player = session.createCharacter(AccountId::generate(), "Jumper");
        const auto id = player->mActor.mId;
        session.addPlayer(*player);
        finishCreation(session, scripts, id);
        const auto graph = session.graph();
        const auto actor = graph->find("actor:" + std::to_string(id));
        const auto stat = [&](const char* key) { return std::get<double>(actor->mState.mAttributes.at(key)); };
        const double health = stat("Health");
        check(stat("Acrobatics") == 5, "Incorrect Imperial Acrobatics");
        const auto& settings = graph->mRecords->collection("GameSettings");
        check(std::get<double>(settings.at("fjumpheightmax").mFields.at("Value")) == 164, "Missing jump GMST");
        const auto start = actor->mState.mPosition;
        double height = 0;
        unsigned tick = 0;
        for (; tick < 120; ++tick)
        {
            const auto pose = session.stepPlayer(id, MovementIntent{ tick + 1, { .mJump = tick == 0 || tick == 5 } },
                scripts.movement(), movementSeconds);
            check(pose.has_value(), "Jump step rejected");
            scripts.step(movementSeconds);
            height = std::max(height, double(pose->mZ - start.mZ));
            if (pose->mGrounded)
                break;
        }
        std::cout << "Jump apex " << height << " duration " << (tick + 1) * movementSeconds << '\n';
        check(std::abs(height - 69.) < 2 && tick < 120, "Incorrect jump height, midair relaunch or missing landing");
        check(stat("Health") == health, "Level jump inflicted fall damage");

        // Multiple accepted substeps in one simulation tick must each contribute their own time.
        const auto drop = [&](const LuaV2::ObjectPtr& subject, float dt, float speed) {
            for (int i = 0; i < 5; ++i)
                graph->mAirborneSteps.push_back(
                    { subject, subject->mState.mTravelSequence, -speed * dt, dt, i == 0, i == 4, false });
            scripts.step(movementSeconds);
        };
        drop(actor, .03f, 650);
        check(stat("Health") == health, "Fall under time threshold inflicted damage");
        drop(actor, .1f, 540);
        check(stat("Health") == health, "Slow descent inflicted fall damage");
        drop(actor, .1f, 650);
        const double damage = (.5 - .2) * 80 * (1.25 - .01 * 5 / 100);
        check(std::abs(health - stat("Health") - damage) < .001, "Fall time or Acrobatics scaling was lost");

        // Placed NPCs and creatures use their own effective Acrobatics, independent of the player.
        for (const auto form : { 0x32a15, 0x37e41 })
        {
            const auto placed = graph->find(std::to_string(form));
            graph->setAttribute(placed, "Health", 100., true);
            graph->setAttribute(placed, "Acrobatics", 75., true);
            graph->setAttribute(placed, "AcrobaticsModifier", 25., true);
            drop(placed, .1f, 540);
            drop(placed, .1f, 650);
            const auto remaining = std::get<double>(placed->mState.mAttributes.at("Health"));
            check(std::abs(remaining - (100 - 24 * 1.24)) < .001, "Incorrect placed actor fall damage");
        }
    }

    void testOpening(Network::WorldSession session)
    {
        using namespace Network;
        session.startObjects();
        SessionScripts scripts(session);
        session.prepareSpawn(scripts.movement());
        const auto* player = session.createCharacter(AccountId::generate(), "Prisoner");
        session.addPlayer(*player);
        scripts.dispatchWorldEvents();
        const auto graph = session.graph();
        const auto sender = "player:" + std::to_string(player->mActor.mId);
        const auto actor = graph->find("actor:" + std::to_string(player->mActor.mId));
        const auto stage = [&] { return questStage(*graph); };
        const auto send = [&](std::vector<LuaV2::RemoteMessage::Argument> args) {
            graph->deliver({ "Oblivion.Interaction", std::move(args), sender });
            scripts.dispatchWorldEvents();
        };
        std::vector<int> transitions;
        std::map<int, std::set<std::string>> packages;
        const auto advance = [&](int target) {
            int previous = stage();
            std::map<int, LuaV2::Point> positions;
            for (int tick = 0; tick < 7200 && stage() < target; ++tick)
            {
                scripts.step(movementSeconds);
                session.stepKinematics(movementSeconds);
                if (target == 26)
                    session.stepDynamics(movementSeconds);
                for (int id : { 0x1fc43, 0x32a15, 0x32a16, 0x32a17, 0x32a18 })
                {
                    const auto node = graph->find(std::to_string(id));
                    const auto p = node->mState.mPosition;
                    if (const auto it = node->mPrivate.find("CurrentPackageId"); it != node->mPrivate.end())
                        packages[id].insert(std::get<std::string>(it->second));
                    auto& old = positions[id];
                    const auto change = std::hypot(p.mX - old.mX, p.mY - old.mY);
                    check(!tick || change < 24, "Escort skipped a section of the route: " + std::to_string(id));
                    old = p;
                }
                if (stage() != previous)
                {
                    previous = stage();
                    transitions.push_back(previous);
                    std::cout << "Charactergen " << previous << " at " << tick << std::endl;
                }
            }
            check(stage() == target, "Opening stalled at stage " + std::to_string(stage()));
        };
        send({ "Create", "Prisoner", "Invalid", "Male" });
        check(stage() == 5, "Invalid race accepted");
        const auto initial = actor->mState.mPosition;
        const auto facing = actor->mState.mRotation;
        session.stepPlayer(player->mActor.mId,
            MovementIntent{ 1, { .mForward = 1, .mJump = true, .mYaw = 0, .mHasFacing = true } },
            scripts.movement(), movementSeconds);
        check(actor->mState.mPosition.mX == initial.mX && actor->mState.mPosition.mY == initial.mY
                && actor->mState.mPosition.mZ <= initial.mZ && actor->mState.mRotation.mZ == facing.mZ,
            "Unfinished character could move or turn");
        const auto cells = graph->mActiveCells;
        const auto objects = graph->objects().size();
        const auto marker = graph->lookupReference(std::to_string(0x22b89), actor);
        const auto here = graph->lookupReference(actor->mState.mId, actor);
        check(marker && here && marker->mCell == "cell:ImperialSewersElvenGardens01"
                && !marker->mActive && marker->mSpace != here->mSpace && graph->mActiveCells == cells
                && graph->objects().size() == objects,
            "Baurus package lookup must resolve the remote marker without activating its cell");
        const auto setPoints = graph->mSetLinkedPathPoints;
        int loads = 0;
        graph->mSetLinkedPathPoints = [&](const LuaV2::ObjectState& state, bool enabled) {
            const bool applied = setPoints(state, enabled);
            if (applied && state.mNetworkId == 0x3e31c && !enabled)
                ++loads;
            return applied;
        };
        send({ "Create", "Aelia", "Imperial", "Female" });
        check(stage() == 5 && !actor->mState.mAttributes.contains("RaceMenu"), "Skipped tutorial delay");
        for (int tick = 0; tick < physicsHz; ++tick)
            scripts.step(movementSeconds);
        check(stage() == 5, "Tutorial timer fired early");
        check(loads == 1, "OnLoad did not disable the crumbling wall path point exactly once");
        advance(6);
        transitions.clear();
        check(actor->mState.mAttributes.at("Speechcraft") == LuaV2::Value(15.), "Missing Imperial Speechcraft bonus");
        const auto pack = graph->find("inventory:" + actor->mState.mId);
        const double strength = std::get<double>(actor->mState.mAttributes.at("Strength"));
        check(pack && pack->mState.mCapacity == strength * 5, "Character strength did not set capacity");
        graph->setAttribute(actor, "Strength", strength + 5, true);
        check(pack->mState.mCapacity == (strength + 5) * 5, "Strength change left capacity stale");
        graph->setAttribute(actor, "Strength", strength, true);
        send({ "Create", "Second", "Nord", "Male" });
        send({ "Answer", "Finish" });
        check(stage() == 6 && actor->mState.mAttributes.at("CharacterName") == LuaV2::Value(std::string("Aelia")),
            "Repeated character generation or skipped audience");
        const auto irons = graph->equipped(actor->mState.mId, "Hands");
        check(irons && irons->mState.mRecord == "record:oblivion.esm:0xbe335"
                && graph->equipped(actor->mState.mId, "UpperBody")
                && graph->equipped(actor->mState.mId, "LowerBody")
                && graph->equipped(std::to_string(0x32a17), "Hair"), "Missing starting equipment");
        const auto ready = readMovement(makeMovement({ 2, { .mRun = true, .mStance = LuaV2::Stance::Weapon,
            .mThirdPerson = true, .mBlocking = true } }));
        check(ready && ready->mInput.mBlocking && ready->mInput.mThirdPerson && ready->mInput.mRun
                && ready->mInput.mStance == LuaV2::Stance::Weapon,
            "Ready, block and third person did not survive movement replication");
        session.stepPlayer(player->mActor.mId, *ready, scripts.movement(), movementSeconds);
        check(actor->mState.mAttributes.at("Blocking") == LuaV2::Value(true)
                && actor->mState.mAttributes.at("Running") == LuaV2::Value(true),
            "Player movement flags were not published");
        session.stepPlayer(player->mActor.mId, MovementIntent{ 3, {} }, scripts.movement(), movementSeconds);
        check(actor->mState.mAttributes.at("Blocking") == LuaV2::Value(false), "Block stayed active after release");
        // ValenDrethScript waits until the player approaches his marker.
        auto approachOnFoot = approach;
        approachOnFoot.mRun = false;
        for (unsigned seq = 4; seq < 16; ++seq)
            session.stepPlayer(player->mActor.mId, MovementIntent{ seq, approachOnFoot }, scripts.movement(), movementSeconds);
        advance(10);
        // StartupQuest has no prison-specific binding. Its own GameMode block
        // stops the quest, which must survive a checkpoint without restarting.
        const auto verifyStopped = [](const auto& pages) {
            const auto it = pages.find("OBQuestState/oblivion.esm:0x255df");
            check(it != pages.end(), "StartupQuest did not execute StopQuest");
            const auto& state = std::get<Persistence::Value::Map>(it->second.mData);
            check(!std::get<bool>(state.at("Running").mData), "StartupQuest restarted");
        };
        verifyStopped(graph->mWorldPages);
        const auto verifyRemote = [](const auto& world) {
            for (const auto id : { 0x20096u, 0x35cadu })
            {
                const auto key = std::to_string(id);
                const auto snapshot = world.graph()->lookupReference(key, {});
                check(snapshot && !snapshot->mActive && !snapshot->mDisabled && !world.graph()->find(key)
                        && world.placementOverrides().contains(id) && world.placementOverrides().at(id),
                    "Remote quest placement was not enabled without streaming: " + key);
            }
        };
        verifyRemote(session);
        // MS91 checks these disabled actors in sequence while the player is in prison.
        for (const auto id : { 0x85955u, 0x85957u, 0x85958u, 0x85959u })
        {
            const auto ref = graph->lookupReference(std::to_string(id), actor);
            check(ref && ref->mActorLife && !ref->mActorLife->mDead && ref->mDisabled && !ref->mActive,
                "MS91 actor must be disabled and alive before the encounter");
        }
        check(graph->setActorLife(0x85955, { true, 0.0 }, actor), "Cannot change the distant MS91 actor");
        // Simulate missing navigation for longer than the old teleport timeout.
        const auto navigation = graph->mNavigation;
        graph->mNavigation = {};
        const auto emperor = graph->find(std::to_string(0x32a18));
        const auto start = emperor->mState.mPosition;
        for (int tick = 0; tick < 6 * physicsHz; ++tick)
        {
            scripts.step(movementSeconds);
            session.stepKinematics(movementSeconds);
        }
        check(stage() == 10 && start == emperor->mState.mPosition, "Blocked escort teleported");
        graph->mNavigation = navigation;
        advance(13);
        for (int tick = 0; tick < physicsHz; ++tick)
            scripts.step(movementSeconds);
        check(stage() == 13, "Player outside the trigger advanced the scene");
        const auto checkHeading = [&](int id, std::string_view name) {
            const auto marker = session.worldContent()->markerTransform(name);
            const auto& state = graph->find(std::to_string(id))->mState;
            check(marker && std::cos(state.mRotation.mZ - marker->rot[2]) > 0.9998f,
                "Incorrect arrival facing at " + std::string(name) + " yaw " + std::to_string(state.mRotation.mZ));
        };
        checkHeading(0x32a15, "CGMarkerARenote");
        checkHeading(0x32a16, "CGMarkerAGlenroy");
        checkHeading(0x32a18, "CGMarkerAEmperor");
        const auto trigger = graph->find(std::to_string(0x97a3b));
        check(trigger && session.worldContent()->mTriggers, "Missing authored trigger volume");
        for (unsigned seq = 16; seq < 180 && stage() == 13; ++seq)
        {
            const auto& feet = actor->mState.mPosition;
            const float yaw = std::atan2(810.f - feet.mX, -45.f - feet.mY);
            session.stepPlayer(player->mActor.mId,
                MovementIntent{ seq, { .mForward = 1, .mRun = true, .mYaw = yaw, .mHasFacing = true } },
                scripts.movement(), movementSeconds);
            scripts.step(movementSeconds);
        }
        check(stage() == 14 && trigger->mState.mAttributes.contains("Disabled"),
            "Player did not trip and disable the authored sensor");
        check(actor->mState.mAttributes.at("PlayerControlsDisabled") == LuaV2::Value(true),
            "DisablePlayerControls did not reach the player");
        const auto blocked = actor->mState.mPosition;
        const auto turn = session.stepPlayer(player->mActor.mId,
            MovementIntent{ 180, { .mForward = 1, .mJump = true, .mYaw = -0.75f, .mPitch = 0.25f, .mHasFacing = true } },
            scripts.movement(), movementSeconds);
        check(turn && turn->mYaw == -0.75f && turn->mPitch == 0.25f && actor->mState.mRotation.mZ == turn->mYaw,
            "DisablePlayerControls blocked camera or character rotation");
        check(actor->mState.mPosition.mX == blocked.mX && actor->mState.mPosition.mY == blocked.mY
                && actor->mState.mPosition.mZ <= blocked.mZ,
            "Player moved or jumped while controls were disabled");
        transitions.push_back(14);
        advance(17);
        // The greeting package approaches the listener after the stage change.
        const auto& dialogue = actor->mState.mAttributes;
        for (int tick = 0; tick < 10 * physicsHz && !dialogue.contains("DialogueSpeaker"); ++tick)
        {
            scripts.step(movementSeconds);
            session.stepKinematics(movementSeconds);
        }
        check(dialogue.contains("DialogueSpeaker") && std::get<double>(dialogue.at("DialogueSpeaker")) == 0x32a18,
            "The Emperor did not initiate dialogue");
        const auto gate = graph->find(std::to_string(0x1fc44));
        check(gate->mState.mOpen && !gate->mState.mMotion, "Escort did not open the gate");
        check(emperor->mState.mAttributes.at("Running") == LuaV2::Value(false), "Escort should default to walking");
        const auto* guest = session.createCharacter(AccountId::generate(), "Guest");
        check(guest != nullptr, "Guest could not join the audience");
        session.addPlayer(*guest);
        scripts.dispatchWorldEvents();
        const auto guestSender = "player:" + std::to_string(guest->mActor.mId);
        graph->deliver({ "Oblivion.Interaction", { "Create", "Lars", "Nord", "Male" }, guestSender });
        scripts.dispatchWorldEvents();
        check(stage() == 17, "Late arrival reset the quest");
        const auto guestActor = graph->find("actor:" + std::to_string(guest->mActor.mId));
        check(!guestActor->mState.mAttributes.contains("PlayerControlsDisabled"),
            "The speaker's control lock leaked to a late joiner");
        check(guestActor->pages().mLocal.contains("Quests/MQ01"), "Late arrival missed the journal");
        graph->deliver({ "Oblivion.Interaction", { "Answer", "Finish", std::get<double>(dialogue.at("DialogueRevision")) },
            guestSender });
        scripts.dispatchWorldEvents();
        check(!guestActor->mState.mAttributes.contains("DialogueSpeaker") && dialogue.contains("DialogueSpeaker"),
            "Guest took over another listener's conversation");
        const auto revision = [&] { return std::get<double>(dialogue.at("DialogueRevision")); };
        const double initialRevision = revision();
        send({ "Answer", "Finish", initialRevision });
        check(stage() == 17 && dialogue.contains("DialogueSpeaker"), "Skipped the Emperor's dialogue");
        for (int i = 0; i < 4; ++i)
        {
            const auto choices = std::get<std::string>(dialogue.at("DialogueChoices"));
            check(!choices.empty(), "Missing Emperor dialogue topic");
            const auto choice = choices.substr(0, choices.find('|'));
            const auto current = revision();
            send({ "Answer", choice, current - 1 });
            check(revision() == current, "Accepted a stale dialogue revision");
            send({ "Answer", choice, current });
            check(revision() > current, "Displayed topic did not advance the conversation");
        }
        check(std::get<std::string>(dialogue.at("DialogueChoices")).empty(), "Unexpected additional dialogue");
        send({ "Answer", "Finish", revision() });
        advance(18);
        const auto captain = graph->find(std::to_string(0x32a15));
        const auto switchMarker = session.worldContent()->markerTransform("CGMarkerBRenote");
        const auto wall = graph->find(std::to_string(0x1fc41));
        check(captain && switchMarker && wall, "Missing activation package fixtures");
        const auto markerDistance = [&] {
            const auto& p = captain->mState.mPosition;
            return std::hypot(p.mX - switchMarker->pos[0], p.mY - switchMarker->pos[1]);
        };
        // Block the captain's interaction rays briefly, including alternate
        // sightlines to the switch mesh. She must wait for a clear surface.
        const auto ray = graph->mInteractionRay;
        bool probed = false;
        graph->mInteractionRay = [&](const LuaV2::ObjectPtr& observer, Physics::Point from, Physics::Point to)
            -> std::optional<Physics::Hit> {
            if (observer != captain)
                return ray(observer, from, to);
            probed = true;
            return Physics::Hit{ from, { 0, -1, 0 }, 0.f };
        };
        const auto initialDistance = markerDistance();
        for (int tick = 0; tick < 2 * physicsHz; ++tick)
        {
            scripts.step(movementSeconds);
            session.stepKinematics(movementSeconds);
            check(markerDistance() <= initialDistance + 4, "Captain detoured away from the nearby switch marker");
        }
        check(probed && !wall->mState.mMotion && !wall->mState.mOpen, "Activated the passage through an obstruction");
        graph->mInteractionRay = ray;
        for (int tick = 0; tick < 2 * physicsHz && !wall->mState.mMotion; ++tick)
        {
            scripts.step(movementSeconds);
            session.stepKinematics(movementSeconds);
        }
        check(wall->mState.mMotion && markerDistance() < 46, "Captain missed the switch activation position");
        checkHeading(0x32a15, "CGMarkerBRenote");
        advance(20);
        check(!actor->mState.mAttributes.contains("PlayerControlsDisabled"),
            "EnablePlayerControls did not restore gameplay");
        check(transitions == std::vector<int>{ 9, 10, 12, 13, 14, 15, 16, 17, 18, 19, 20 },
            "Unexpected Charactergen stage transitions");
        check(packages[0x32a16].contains("oblivion.esm:0x32b16"), "Missing Glenroy approach package");
        check(packages[0x32a18].contains("oblivion.esm:0x2c2f0"), "Missing Emperor greeting package");
        check(packages[0x32a15].contains("oblivion.esm:0x4d84d"), "Missing Renote switch package");
        const auto& messages = graph->mReplication.mOutgoing;
        check(std::ranges::count_if(messages, [](const auto& message) {
            return message.mName == "Oblivion.Speech" && message.mArguments.size() >= 4
                && std::get<double>(message.mArguments[0]) == 0x32a17
                && std::get<double>(message.mArguments[1]) == 0x14
                && std::get<std::string>(message.mArguments[3]) == "oblivion.esm:0x32b13";
        }) == 1, "Baurus did not address the player exactly once at the passage");
        check(wall->mState.mOpen && !wall->mState.mMotion, "Passage did not finish opening");
        // The leader's package advances the quest. The followers still have to walk the remaining distance.
        for (int tick = 0; tick < 30 * physicsHz && emperor->mState.mPosition.mY <= 2000; ++tick)
        {
            scripts.step(movementSeconds);
            session.stepKinematics(movementSeconds);
        }
        check(emperor->mState.mPosition.mY > 2000, "Emperor missed the ambush room");
        check(loads == 1, "A late join or rescan replayed OnLoad");
        graph->mSetLinkedPathPoints = setPoints;
        check(!graph->mCast({ { 690, 60, 0 }, { 690, 305, 0 } }), "An invisible wall blocked the opening");
        // Both players must cross the passage before either reaches the
        // ambush trigger. The scripted wall closes behind the first arrival.
        unsigned playerSequence = 180;
        unsigned guestSequence = 0;
        const auto followPassage = [&](const auto* source, bool enter)
        {
            const auto id = source->mActor.mId;
            const auto& feet = graph->find("actor:" + std::to_string(id))->mState.mPosition;
            auto& sequence = source == player ? playerSequence : guestSequence;
            const auto walk = [&](float x, float y) {
                for (int tick = 0; tick < 300; ++tick)
                {
                    scripts.step(movementSeconds);
                    session.stepKinematics(movementSeconds);
                    if (std::hypot(x - feet.mX, y - feet.mY) < 18)
                        return;
                    const float yaw = std::atan2(x - feet.mX, y - feet.mY);
                    session.stepPlayer(id,
                        MovementIntent{ ++sequence, { .mForward = 1, .mRun = true, .mYaw = yaw, .mHasFacing = true } },
                        scripts.movement(), movementSeconds);
                }
                throw std::runtime_error("Opening blocked for " + std::to_string(id) + " at " + std::to_string(feet.mX)
                    + "," + std::to_string(feet.mY) + "," + std::to_string(feet.mZ) + " toward " + std::to_string(x)
                    + "," + std::to_string(y));
            };
            if (enter)
            {
                walk(670, 30);
                walk(662, source == player ? 650.f : 400.f);
                return;
            }
            walk(660, 1274);
            walk(736, 1385);
            walk(871, 1452);
            walk(1381, 1454);
            walk(1386, 1630);
            walk(1285, 1660);
            walk(310, 1665);
            walk(156, 1690);
            walk(0, 1705);
            walk(0, 1870);
            walk(source == player ? -70.f : 70.f, 1910);
        };
        followPassage(player, true);
        followPassage(guest, true);
        check(wall->mState.mOpen, "Passage closed before either player reached the ambush");
        followPassage(player, false);
        followPassage(guest, false);
        check(stage() >= 22, "Approaching the authored markers did not start the ambush");
        check(!wall->mState.mOpen, "Backward group did not close the wall");
        const auto fighting = [&] {
            for (const auto id : { 0x178c4, 0x178c3, 0x14a30, 0x14a2c })
                if (graph->find(std::to_string(id))->mState.mAttributes.contains("CombatTarget"))
                    return true;
            return false;
        };
        for (int tick = 0; tick < 7200 && stage() < 26 && !fighting(); ++tick)
        {
            scripts.step(movementSeconds);
            session.stepKinematics(movementSeconds);
        }
        check(fighting() && stage() < 26, "Missing live combat checkpoint");
        bool mutualCombat = false;
        for (const auto id : { 0x178c4, 0x178c3, 0x14a30, 0x14a2c })
        {
            const auto key = std::to_string(id);
            const auto& state = graph->find(key)->mState;
            if (!state.mAttributes.contains("CombatTarget"))
                continue;
            const auto form = static_cast<int>(std::get<double>(state.mAttributes.at("CombatTarget")));
            if (form != 0x14)
            {
                const auto& defender = graph->find(std::to_string(form))->mState.mAttributes;
                check(defender.contains("CombatTarget") && std::get<bool>(defender.at("InCombat"))
                        && std::get<std::string>(defender.at("Stance")) == "Weapon",
                    "Defender waited for a hit before entering combat");
                if (std::get<double>(defender.at("CombatTarget")) == id && !state.mAttributes.contains("AttackSequence"))
                    mutualCombat = true;
            }
            check(std::get<bool>(state.mAttributes.at("Running")), "Combat pursuit did not request running");
            check(state.mAttributes.at("Stance") == LuaV2::Value(std::string("Weapon")), "Missing combat stance");
            for (const auto& [slot, record] : std::map<std::string, std::string>{
                     { "Head", "51b47" }, { "UpperBody", "33525" }, { "CarriedRight", "26274" } })
            {
                const auto item = graph->equipped(key, slot);
                check(item && item->mState.mRecord.ends_with(record), "Missing bound equipment in " + slot);
            }
        }
        check(mutualCombat, "No reciprocal combat target before the first swing");
        const auto checkpoint = stage();
        auto db = Persistence::openDatabase(":memory:");
        Persistence::Store store(*db);
        store.createSchema();
        restoreInventories(store, session);
        LuaV2::InventoryRequest remove{ LuaV2::InventoryAction::Unequip, irons->mState.mId, {}, "Head",
            1, irons->mState.mRevision };
        check(!graph->mExecuteInventory(actor->mState.mId, remove, true), "Invalid slot accepted");
        remove.mSlot = "Hands";
        check(graph->mExecuteInventory(actor->mState.mId, remove, true), "Could not remove wrist irons");
        writeSimulation(store, session);
        writeInventories(store, session);
        WorldSession restored(session.fingerprint(), session.door(), session.identity(), session.scripts(),
            session.saveFingerprint(), session.worldContent());
        restored.startObjects();
        restoreInventories(store, restored);
        SessionScripts resumed(restored);
        restored.prepareSpawn(resumed.movement());
        for (const auto* source : { player, guest })
        {
            const auto* saved = restored.selectCharacter(source->mAccount, source->mCharacter);
            check(saved != nullptr, "Lost player after the escort");
            check(saved->mActor.mY > 1850, "Lost player checkpoint position");
            restored.addPlayer(*saved, false);
            restoreCharacterInventory(store, restored, *saved);
            resumed.dispatchWorldEvents();
            const auto hands = restored.graph()->equipped("actor:" + std::to_string(saved->mActor.mId), "Hands");
            check(bool(hands) == (source == guest), "Saved equipment was lost or replaced by the starting outfit");
            const auto& fields
                = restored.graph()->find("actor:" + std::to_string(saved->mActor.mId))->mState.mAttributes;
            check(std::get<std::string>(fields.at("CharacterName")) == (source == player ? "Aelia" : "Lars")
                    && !fields.contains("DialogueSpeaker"),
                "Restored characters shared a name or dialogue");
            const auto& pages = restored.graph()->find("actor:" + std::to_string(saved->mActor.mId))->pages().mLocal;
            check(pages.contains("OBTalked/oblivion.esm:0x32a18") == (source == player),
                "Restored conversation history was shared between listeners");
            const auto& journal = std::get<Persistence::Value::Map>(pages.at("Quests/MQ01").mData);
            const auto& history = std::get<Persistence::Value::Array>(journal.at("History").mData);
            check(std::ranges::count_if(history, [](const auto& row) {
                const auto& data = std::get<Persistence::Value::Map>(row.mData);
                return std::get<std::string>(data.at("Text").mData).find("&sUActnForward;") != std::string::npos;
            }) == 1, "Missing or duplicated tutorial journal entry");
            const auto& entry = std::get<Persistence::Value::Map>(history.front().mData);
            check(std::get<std::string>(entry.at("Text").mData).find("&sUActnForward;") != std::string::npos,
                "Expected authored keyboard tutorial text");
        }
        resumed.step(movementSeconds);
        verifyStopped(restored.graph()->mWorldPages);
        verifyRemote(restored);
        const auto savedMogens = restored.graph()->lookupReference(std::to_string(0x85955), {});
        check(savedMogens && savedMogens->mActorLife && savedMogens->mActorLife->mDead
                && !savedMogens->mActive && !restored.graph()->find(savedMogens->mId),
            "SQLite restore lost the distant actor's death or streamed its cell");
        check(questStage(*restored.graph()) == checkpoint
                && !restored.graph()->find(wall->mState.mId)->mState.mOpen
                && restored.graph()->find(std::to_string(0x32a18))->mState.mPosition.mY > 2000,
            "Checkpoint lost quest stage, passage or escort position");
        for (int tick = 0; tick < 7200 && questStage(*restored.graph()) < 26; ++tick)
        {
            resumed.step(movementSeconds);
            restored.stepKinematics(movementSeconds);
        }
        check(questStage(*restored.graph()) == 26, "Restored ambush stalled at "
                + std::to_string(questStage(*restored.graph())));
        const auto firstMessage = messages.size();
        advance(26);
        for (const auto id : { 0x178c4, 0x178c3, 0x14a30, 0x14a2c, 0x32a15 })
            for (const auto& world : { graph, restored.graph() })
                check(world->find(std::to_string(id))->mState.mAttributes.contains("Dead"),
                    "Ambush death missing for " + std::to_string(id));

        for (const auto& world : { graph, restored.graph() })
            check(!world->equipped(std::to_string(0x178c4), "CarriedRight"), "Bound mace persisted after death");

        // Follow the Blades into the chamber. The authored warning requires a
        // nearby player. Staying at the passage leaves Baurus out of range.
        bool observedMotion = false;
        const auto& bricks = graph->find(std::to_string(0x3e31c))->mState;
        const auto collapsed = [&] {
            return bricks.mAttributes.contains("Destroyed") && !bricks.mMotion
                && graph->find(std::to_string(0x492ec))->mState.mAttributes.contains("AnimationSequence");
        };
        std::vector<int> postCombat;
        const auto& feet = actor->mState.mPosition;
        for (int tick = 0; tick < 120 * physicsHz; ++tick)
        {
            scripts.step(movementSeconds);
            session.stepKinematics(movementSeconds);
            session.stepDynamics(movementSeconds);
            if (tick > 100 && feet.mY < 2860)
            {
                const float yaw = std::atan2(-90.f - feet.mX, 2870.f - feet.mY);
                session.stepPlayer(player->mActor.mId,
                    MovementIntent{ ++playerSequence, { .mForward = 1, .mRun = true, .mYaw = yaw, .mHasFacing = true } },
                    scripts.movement(), movementSeconds);
            }
            if (postCombat.empty() || postCombat.back() != stage())
                postCombat.push_back(stage());
            if (!observedMotion && bricks.mMotion && bricks.mMotion->sample(session.motionTime()) > 0.25f)
            {
                const auto join = readObjectUpdate(makeObjectUpdate(bricks, false, {}, false, session.motionTime()));
                check(join && join->mState.mMotion && join->mState.mMotion->mFrom > 0.25f
                        && join->mState.mAttributes.contains("AnimationSequence"),
                    "Mid-collapse snapshot lost the clip or restarted its motion");
                observedMotion = true;
            }
            if (collapsed())
                break;
        }
        check(postCombat == std::vector<int>{ 26, 27, 28, 29 }, "Post-combat conversation stalled or skipped stages");
        std::vector<std::string> exchange;
        for (auto i = firstMessage; i < messages.size(); ++i)
        {
            const auto& message = messages[i];
            if (message.mName != "Oblivion.Speech")
                continue;
            const auto& args = message.mArguments;
            const auto speaker = std::get<double>(args.at(0));
            const auto listener = std::get<double>(args.at(1));
            const auto& info = std::get<std::string>(args.at(3));
            if (info == "oblivion.esm:0x4ea44" || info == "oblivion.esm:0x5144a")
                check(speaker == 0x32a17 && listener == 0x32a18, "Baurus addressed the wrong listener");
            else if (info == "oblivion.esm:0x4ea45")
                check(speaker == 0x32a18 && listener == 0x32a17, "The Emperor addressed the wrong listener");
            else
                continue;
            exchange.push_back(info);
        }
        check(exchange
                == std::vector<std::string>{ "oblivion.esm:0x4ea44", "oblivion.esm:0x4ea45", "oblivion.esm:0x5144a" },
            "Expected one HELLO, reply and GOODBYE for both players");
        const auto tutorialDone = [&](std::string_view key) {
            const auto& value = graph->mWorldPages.at("OBStageHistory/oblivion.esm:0x1e723");
            return std::get<Persistence::Value::Map>(value.mData).contains(std::string(key));
        };
        check(tutorialDone("24") && std::get<bool>(graph->mWorldPages.at("OBLinkedPoints/oblivion.esm:0x3e31c").mData),
            "Wall activation did not advance MQ01 or reopen the path");
        check(observedMotion && collapsed() && std::get<std::string>(bricks.mAttributes.at("AnimationSequence")) == "Unequip",
            "Loose bricks did not collapse");
        for (const auto id : { 0x492ea, 0x492eb, 0x492ec })
        {
            const auto& dust = graph->find(std::to_string(id))->mState;
            check(dust.mMotion && std::get<std::string>(dust.mAttributes.at("AnimationSequence")) == "Forward",
                "Missing dust sequence");
        }
        for (const auto id : { 0x37e41, 0x37e42 })
        {
            const auto& rat = graph->find(std::to_string(id))->mState;
            check(rat.mAttributes.contains("CombatTarget") && std::get<double>(rat.mAttributes.at("CombatTarget")) == 0x14,
                "Rat did not target the player");
            check(std::abs(rat.mBounds.mHeight - 40.f) < .01f
                    && readObjectUpdate(makeObjectUpdate(rat, false, {}, false, session.motionTime())),
                "Rat skeleton bounds missing or rejected by peer");
        }

        const auto late = readObjectUpdate(makeObjectUpdate(bricks, false, {}, false, session.motionTime()));
        check(late && late->mState.mAttributes.contains("Destroyed")
                && late->mState.mAttributes.contains("AnimationSequence") && !late->mState.mMotion
                && std::ranges::equal(late->mState.mRigidBodies, bricks.mRigidBodies, {},
                    &Physics::RigidState::mPose, &Physics::RigidState::mPose),
            "Late join lost the collapsed wall");

        // Descend the stairs, then approach with normal movement input.
        // The attack request contains neither a target nor a damage value.
        for (int tick = 0; tick < 6 * physicsHz && feet.mY < 3190; ++tick)
        {
            const float yaw = std::atan2(-feet.mX, 3200.f - feet.mY);
            session.stepPlayer(player->mActor.mId,
                MovementIntent{ ++playerSequence, { .mForward = 1, .mRun = true, .mYaw = yaw, .mHasFacing = true } },
                scripts.movement(), movementSeconds);
            scripts.step(movementSeconds);
            session.stepKinematics(movementSeconds);
            session.stepDynamics(movementSeconds);
        }
        const auto& corpse = graph->find(std::to_string(0x178c4))->mState;
        const auto attackKeys = session.worldContent()->mLoadAnimationKeys("meshes/characters/_male/onehandattackright.kf");
        check(std::ranges::any_of(attackKeys.mEvents, [](const auto& event) {
            return event.second == "Hit" && event.first > 0 && event.first < 1;
        }), "Missing melee impact marker");
        check(corpse.mRigidBodies.size() == 18, "Humanoid ragdoll missing");
        const auto rig = session.worldContent()->mLoadRagdoll("characters/_male/skeleton.nif");
        const auto jointPoint = [&](const Resource::SwingJoint::End& end) {
            const auto part = std::ranges::find(rig->mParts, end.mBody, &Resource::RigidPart::mBody);
            const auto& pose = corpse.mRigidBodies.at(part - rig->mParts.begin()).mPose;
            const auto& q = pose.mRotation;
            const auto& p = pose.mPosition;
            const glm::vec3 local(part->mFrame * glm::vec4(end.mPivot, 1));
            return glm::vec3(p.mX, p.mY, p.mZ) + glm::quat(q[3], q[0], q[1], q[2]) * local;
        };
        float top = 0;
        for (const auto& joint : rig->mJoints)
        {
            const auto point = jointPoint(joint.mA);
            const float gap = glm::distance(point, jointPoint(joint.mB));
            check(gap < 10, "Detached ragdoll joint: " + std::to_string(gap));
            top = std::max(top, point.z - corpse.mPosition.mZ);
        }
        check(top < 80, "Corpse remained upright: " + std::to_string(top));
        check(graph->find(std::to_string(0x32a17))->mState.mAttributes.contains("AttackSequence"),
            "Baurus never swung his weapon");
        check(bricks.mRigidBodies.size() == 13, "Keyframed bricks were not released to Jolt");
        for (const auto id : { 0x37e42, 0x37e41 })
        {
            const auto rat = graph->find(std::to_string(id));
            for (int tick = 0; tick < 40 * physicsHz && !rat->mState.mAttributes.contains("Dead"); ++tick)
            {
                const auto& point = rat->mState.mPosition;
                const float yaw = std::atan2(point.mX - feet.mX, point.mY - feet.mY);
                const float forward = std::hypot(point.mX - feet.mX, point.mY - feet.mY) > 64 ? 1.f : 0.f;
                session.stepPlayer(player->mActor.mId,
                    MovementIntent{ ++playerSequence, { .mForward = forward, .mYaw = yaw, .mHasFacing = true,
                        .mStance = LuaV2::Stance::Weapon } }, scripts.movement(), movementSeconds);
                if (tick % (physicsHz / 4) == 0)
                    send({ "Attack" });
                scripts.step(movementSeconds);
                session.stepKinematics(movementSeconds);
                session.stepDynamics(movementSeconds);
            }
            check(rat->mState.mAttributes.contains("Dead"), "Rat never reached melee range or attack failed");
            check(actor->mState.mAttributes.contains("AttackSequence"), "Player swing was not published");
            check(!tutorialDone("15"), "Rat tutorial bypassed its authored delay");
        }
        check(std::get<double>(graph->mWorldPages.at("OBDeathCounts/oblivion.esm:0x4e870").mData) == 2,
            "Missing rat death count");
        for (int tick = 0; tick < 15 * physicsHz && !tutorialDone("15"); ++tick)
        {
            scripts.step(movementSeconds);
            session.stepKinematics(movementSeconds);
            session.stepDynamics(movementSeconds);
        }
        check(graph->find(std::to_string(0x37e41))->mState.mRigidBodies.size() == 21, "Rat ragdoll missing");
        check(tutorialDone("15"), "Rat death script did not advance the tutorial");
        writeSimulation(store, session);
        writeInventories(store, session);
        WorldSession after(session.fingerprint(), session.door(), session.identity(), session.scripts(),
            session.saveFingerprint(), session.worldContent());
        after.startObjects();
        restoreInventories(store, after);
        SessionScripts loaded(after);
        after.prepareSpawn(loaded.movement());
        const auto* returning = after.selectCharacter(player->mAccount, player->mCharacter);
        check(returning != nullptr, "Missing returning player");
        after.addPlayer(*returning, false);
        restoreCharacterInventory(store, after, *returning);
        loaded.dispatchWorldEvents();
        loaded.step(movementSeconds);
        check(after.graph()->find(corpse.mId)->mState.mRigidBodies == corpse.mRigidBodies,
            "Save lost the fallen actor pose");
        const auto& saved = after.graph()->find(bricks.mId)->mState;
        check(saved.mRigidBodies == bricks.mRigidBodies && saved.mAttributes.contains("Destroyed")
                && after.worldContent()->sequence(saved)
                && !saved.mMotion && std::get<double>(
                    after.graph()->mWorldPages.at("OBDeathCounts/oblivion.esm:0x4e870").mData) == 2,
            "Save lost collapsed wall or replayed deaths");
        check(std::get<bool>(after.graph()->mWorldPages.at("OBLinkedPoints/oblivion.esm:0x3e31c").mData),
            "Save lost the reopened path");

        // Interrupt the initiator in the restored session. The other NPC must
        // be released and the package must remain eligible for another attempt.
        auto& replay = restored.graph()->mReplication.mOutgoing;
        const auto greetings = [&] {
            return std::ranges::count_if(replay, [](const auto& message) {
                return message.mName == "Oblivion.Speech"
                    && std::get<std::string>(message.mArguments.at(3)) == "oblivion.esm:0x4ea44";
            });
        };
        const auto waitForGreeting = [&](int count) {
            for (int tick = 0; tick < 30 * physicsHz && greetings() < count; ++tick)
            {
                resumed.step(movementSeconds);
                restored.stepKinematics(movementSeconds);
            }
            check(greetings() == count, "Restored Find conversation failed to start or resume");
        };
        waitForGreeting(1);
        const auto guard = restored.graph()->find(std::to_string(0x32a17));
        restored.graph()->setAttribute(guard, "Unconscious", true, true);
        resumed.step(movementSeconds);
        restored.graph()->setAttribute(guard, "Unconscious", std::nullopt, true);
        waitForGreeting(2);
        check(questStage(*restored.graph()) == 26, "Interrupted speech advanced the quest");

        // Run the original nested GetDead checks. Mazoga did not initiate combat,
        // so the authored result is stage 55, and only after the fourth death.
        const auto& history = restored.graph()->mWorldPages;
        const std::string ms91 = "OBStages/oblivion.esm:0x8596c";
        check(!history.contains(ms91), "MS91 advanced after just one death");
        for (const auto id : { 0x85957u, 0x85958u, 0x85959u })
            check(restored.graph()->setActorLife(id, { true, 0.0 }), "Missing remote MS91 actor");
        for (int tick = 0; tick < 900 && !history.contains(ms91); ++tick)
            resumed.step(movementSeconds);
        check(history.contains(ms91) && std::get<double>(history.at(ms91).mData) == 55,
            "MS91 did not observe all four remote deaths");
    }

    void testPassage(Network::WorldSession session)
    {
        using namespace Network;
        using Failure = LuaV2::ActivationFailure;
        session.startObjects();
        SessionScripts scripts(session);
        session.prepareSpawn(scripts.movement());
        const auto* player = session.createCharacter(AccountId::generate(), "Prisoner");
        session.addPlayer(*player);
        scripts.dispatchWorldEvents();
        const auto id = player->mActor.mId;
        const auto& graph = session.graph();
        const auto actor = graph->find("actor:" + std::to_string(id));
        const auto node = [&](unsigned ref) {
            const auto result = graph->find(std::to_string(ref));
            check(bool(result), "Missing activation target " + std::to_string(ref));
            return result;
        };
        const auto request = [&](unsigned ref, Failure expected, std::optional<Physics::Point> hit = {}) {
            Failure failure{};
            const auto result = session.activate(
                id, { ref, node(ref)->mState.mRevision, 1, { 0, hit } }, scripts.activation(), {}, &failure);
            check(failure == expected && (result == LuaV2::ActivationDecision::Standard) == (expected == Failure::None),
                "Activation " + std::to_string(ref) + " returned " + std::string(LuaV2::failureName(failure))
                    + " expected " + std::string(LuaV2::failureName(expected)));
        };
        auto& state = actor->mState;
        request(0x1fc44, Failure::Controls);
        finishCreation(session, scripts, id);
        request(0x4e90d, Failure::Reach);
        state.mPosition = { 400, -54, -102 };
        request(0x1fc44, Failure::Locked);
        const auto trigger = node(0x4e90d);
        const auto wall = node(0x1fc41);
        const auto& cast = graph->mCast;
        const Physics::Query across{ { 690, 60, 0 }, { 690, 305, 0 } };
        check(cast(across) && cast(across)->mBodyId == 0x1fc41, "Missing closed wall");
        state.mPosition = { 690, 80, -102 };
        request(0x1fc41, Failure::Progression);
        // The switch faces away from the starting room. Even a valid focus point
        // must not allow reaching through the intervening masonry.
        const Physics::Point button{ 814, 130, -14 };
        request(0x4e90d, Failure::Reach, button);
        state.mPosition = { 894, 130, -126 };
        Failure failure{};
        const auto revision = trigger->mState.mRevision;
        const auto decision = session.activate(
            id, { 0x4e90d, revision, 1, { 0, button } }, scripts.activation(), {}, &failure);
        check(decision == LuaV2::ActivationDecision::Handled && !wall->mState.mOpen && !trigger->mState.mOpen,
            "Player switch script failed: " + std::string(LuaV2::failureName(failure)));
        graph->setOpen(trigger, true);
        graph->setOpen(wall, true);
        session.activate(id, { 0x4e90d, revision, 1, { 0, button } }, scripts.activation(), {}, &failure);
        check(failure == Failure::Stale, "Concurrent switch request changed an already moving wall");
        state.mPosition = { 680, 280, -102 };
        const auto duration = session.worldContent()->mMechanisms.at(0x1fc41).mSeconds;
        check(duration > 0 && wall->mState.mMotion && trigger->mState.mMotion, "Missing Forward animation");
        session.stepKinematics(duration / 2);
        const auto snapshot = readObjectUpdate(makeObjectUpdate(wall->mState, false, {}, false, duration / 2));
        check(snapshot && snapshot->mState.mMotion && wall->mState.mMotion
                && snapshot->mState.mMotion->mFrom == wall->mState.mMotion->sample(duration / 2)
                && snapshot->mState.mMotion->mFrom > 0,
            "Late join lost progress");
        session.stepKinematics(duration);
        check(wall->mState.mMotion && wall->mState.mMotion->mPaused, "Mechanism passed through an actor");
        state.mPosition = { 568, -54, -102 };
        session.stepKinematics(duration);
        check(wall->mState.mOpen && !wall->mState.mMotion && trigger->mState.mOpen && !trigger->mState.mMotion,
            "Passage failed to settle");
        check(!cast(across), "Open passage retained collision");
        check(graph->mTravel(actor, { "ImperialDungeon01", { 690, 65, -102 }, 0, true }), "Approach blocked");
        for (unsigned i = 1; i <= 120; ++i)
            session.stepPlayer(
                id, MovementIntent{ i, { .mForward = 1, .mRun = true } }, scripts.movement(), movementSeconds);
        check(state.mPosition.mY > 270, "Could not walk through passage");

        const auto travel = [&](unsigned ref, const LuaV2::Destination& destination) {
            const auto sequence = state.mTravelSequence;
            request(ref, Failure::None);
            scripts.dispatchWorldEvents();
            check(state.mParent == "cell:" + destination.mCell && state.mTravelSequence == sequence + 1
                    && state.mPosition.mX == std::round(destination.mPosition.mX)
                    && state.mPosition.mY == std::round(destination.mPosition.mY)
                    && std::abs(state.mRotation.mZ - destination.mYaw) < 0.001f,
                "Wrong XTEL arrival " + std::to_string(ref));
        };
        const auto& world = *session.worldContent();
        state.mPosition = world.mPortals.at(0x4f795).mPosition;
        const auto* other = session.createCharacter(AccountId::generate(), "Observer");
        session.addPlayer(*other);
        scripts.dispatchWorldEvents();
        const auto observer = graph->find("actor:" + std::to_string(other->mActor.mId));
        const auto initial = observer->mState.mPosition;
        observer->mState.mPosition = world.mPortals.at(0x4f7a2).mPosition;
        const auto safe = state;
        request(0x4f7a2, Failure::Travel);
        check(state.mPosition == safe.mPosition && state.mParent == safe.mParent && state.mRotation == safe.mRotation
                && state.mTravelSequence == safe.mTravelSequence,
            "Failed travel lost source pose");
        observer->mState.mPosition = initial;
        travel(0x4f7a2, world.mPortals.at(0x4f7a2));
        request(0x4f795, Failure::Locked);
        graph->setAttribute(node(0x4f795), "Locked", false, true);
        travel(0x4f795, world.mPortals.at(0x4f795));
        for (const auto& [source, exit] : { std::pair(0x26c11, 0x225f4), std::pair(0x248b2, 0x25041) })
        {
            const auto& destination = world.mPortals.at(source);
            const auto back = world.readCell(destination.mCell).mPortals.at(exit);
            state.mPosition = back.mPosition;
            request(source, Failure::Locked);
            graph->setAttribute(node(source), "Locked", false, true);
            travel(source, destination);
            request(source, Failure::Reach);
            travel(exit, back);
            check(observer->mState.mPosition == initial && observer->mState.mTravelSequence == 0,
                "Travel changed a second player");
        }

        auto db = Persistence::openDatabase(":memory:");
        Persistence::Store store(*db);
        store.createSchema();
        restoreInventories(store, session);
        writeSimulation(store, session);
        writeInventories(store, session);
        WorldSession restored(session.fingerprint(), session.door(), session.identity(), session.scripts(),
            session.saveFingerprint(), session.worldContent());
        restored.startObjects();
        restoreInventories(store, restored);
        SessionScripts resumed(restored);
        restored.prepareSpawn(resumed.movement());
        for (const auto* source : { player, other })
        {
            const auto* saved = restored.selectCharacter(source->mAccount, source->mCharacter);
            check(saved, "Lost roster entry");
            restored.addPlayer(*saved, false);
            restoreCharacterInventory(store, restored, *saved);
            const auto savedActor = restored.graph()->find("actor:" + std::to_string(saved->mActor.mId));
            const auto& visits = savedActor->pages().mLocal.at("Oblivion/VisitedCells");
            const auto& cells = std::get<Persistence::Value::Map>(visits.mData);
            check(cells.contains("cell:ImperialDungeon01") && (cells.size() > 1) == (source == player),
                "Discoveries lost or shared between characters");
        }
        const auto savedSwitch = restored.graph()->find(trigger->mState.mId);
        const auto savedWall = restored.graph()->find(wall->mState.mId);
        check(savedSwitch && savedWall && savedSwitch->mState.mOpen && savedWall->mState.mOpen
                && !savedSwitch->mPrivate.contains("EscortActorId")
                && !restored.graph()->find(std::to_string(0x248b2))->mPrivate.contains("TravelActorId")
                && !restored.graph()->mCast(across),
            "Restored passage lost state or retained an actor grant");
    }

    void testActorData()
    {
        Render::Skin skin;
        skin.mBones.resize(5);
        skin.mBones[0].mInvBindMatrix = glm::translate(glm::mat4(1.f), glm::vec3(-2, 0, 0));
        Render::Skin::Weights weights{ { 0, .2f }, { 1, .2f }, { 2, .2f }, { 3, .2f }, { 4, .2f } };
        skin.setInfluences({ weights, {}, weights });
        check(skin.mInfluences.size() == 1 && skin.mInfluences.front().first.size() == 5
                && skin.mInfluences.front().second == Render::Skin::Vertices{ 0, 2 },
            "Lost skin influences");
        const auto pose = glm::rotate(glm::translate(glm::mat4(1.f), glm::vec3(7, 0, 0)),
            std::numbers::pi_v<float> / 2, glm::vec3(0, 0, 1));
        std::array<glm::mat4, 5> palette;
        skin.palette(palette, [&](size_t i) { return i == 4 ? nullptr : &pose; });
        check(glm::distance(palette[0][3], glm::vec4(7, -2, 0, 1)) < 1e-5f && palette[1] == pose,
            "Incorrect inverse bind");
        check(palette[4] * glm::vec4(1.f) == glm::vec4(0, 0, 0, 1), "Missing bone affected vertex");
        std::string bytes(64, '\0');
        bytes.replace(0, 8, "FREGM002");
        bytes[8] = bytes[12] = bytes[16] = 1;
        // Single vertex, scale 1, signed offsets on two independent axes.
        bytes.append("\0\0\x80\x3f\x02\0\0\0\0\0", 10);
        bytes.append("\0\0\x80\x3f\0\0\xfc\xff\0\0", 10);
        std::istringstream valid(bytes);
        std::array<float, 1> symmetric{ .5f }, asymmetric{ -.5f };
        auto offsets = Nif::readEgm(valid, symmetric, asymmetric);
        std::array<glm::vec3, 1> vertex{ glm::vec3(1, 1, 1) };
        Render::applyMorph(vertex, offsets, 1);
        check(vertex[0] == glm::vec3(2, 3, 1), "Signed EGM morph");
        std::istringstream decoded(bytes);
        const auto basis = Nif::readEgmBasis(decoded, 1, 1);
        check(basis.evaluate(std::array{ .5f, -.5f }) == offsets, "Cached geometry basis diverged");
        check(basis.evaluate(std::array{ 0.f, 1.f }).front() == glm::vec3(0, -4, 0),
            "A previous preview contaminated the next edit");
        check(basis.evaluate(std::array{ 0.f, 0.f }).front() == glm::vec3(0),
            "Reset did not restore the neutral mesh");
        bytes.pop_back();
        std::istringstream truncated(bytes);
        try
        {
            Nif::readEgm(truncated, symmetric, asymmetric);
        }
        catch (const std::runtime_error&)
        {
            return;
        }
        throw std::runtime_error("Truncated EGM accepted");
    }

    void testActorAssets(const VFS::Manager& vfs, const LuaV2::RecordCatalog& records)
    {
        const auto load = [&](std::string_view path) {
            const VFS::Path::Normalized name(path);
            auto file = std::make_shared<Nif::NIFFile>(name);
            Nif::Reader(*file, nullptr).parse(vfs.get(name));
            return file;
        };
        for (auto path : { "meshes/characters/_male/skeleton.nif", "meshes/creatures/rat/skeleton.nif" })
        {
            auto file = load(path);
            const auto shape = Nif::CollisionLoader().load(*file);
            check(!shape->mUnsupportedJoint && shape->mJoints.size() + 1 == shape->mParts.size()
                    && shape->mParts.size() > 10, "Incomplete skeleton constraints");
        }
        const auto joints = Nif::describeSkeleton(*load("meshes/characters/_male/skeleton.nif"));
        check(!joints.empty(), "Missing skeleton");
        for (size_t i = 0; i < joints.size(); ++i)
            check(joints[i].mParent == Render::NoParent || joints[i].mParent < i, "Invalid skeleton ordering");
        const auto a = glm::mat4(1.f);
        auto b = glm::rotate(a, std::numbers::pi_v<float> / 2, glm::vec3(0, 0, 1));
        b[3].x = 8;
        const auto blend = Render::blendJoint(a, b, .5f);
        check(blend[3].x == 4 && std::abs(blend[0].x - std::sqrt(.5f)) < .001f
                && std::abs(glm::length(blend[0]) - 1) < .001f,
            "Joint transition lost rotation or scale");
        {
            LuaV2::World replica(false);
            LuaV2::ObjectState cell;
            cell.mKind = LuaV2::Kind::Cell;
            cell.mId = "cell:wet";
            cell.mAttributes["WaterLevel"] = 12.;
            replica.put(cell);
            const LuaV2::ReplicaCell cells[]{ { replica, "cell:dry" }, { replica, "cell:wet" } };
            LuaV2::ObjectState actor;
            actor.mKind = LuaV2::Kind::Actor;
            actor.mParent = "cell:dry";
            check(LuaV2::ReplicaCell::forActor(cells, actor) == &cells[0] && cells[0].mWaterLevel < -1e10,
                "Dry cell inherited another cell's water");
            actor.mParent = "cell:wet";
            check(LuaV2::ReplicaCell::forActor(cells, actor) == &cells[1] && cells[1].mWaterLevel == 12.,
                "Actor crossing an active cell boundary lost its destination water level");
            actor.mAttributes["Disabled"] = true;
            check(!LuaV2::ReplicaCell::forActor(cells, actor), "Disabled actor remained visible");
            actor.mAttributes.clear();
            actor.mParent = "cell:outside";
            check(!LuaV2::ReplicaCell::forActor(cells, actor), "Actor outside the active cells remained visible");
        }

        Render::ActorMotion motion;
        constexpr double pi = std::numbers::pi;
        motion.advance({}, pi - .1, 0, 0, .05, 128);
        const auto halfway = motion.advance({ 10, 0, 0 }, -pi + .1, 0, .025, .05, 128);
        check(halfway.mDistance == 5 && std::abs(halfway.mTurn - .1) < 1e-6, "Interpolated turn across the yaw boundary");
        motion.advance({ 10, 0, 0 }, -pi + .1, 0, .025, .05, 128);
        check(motion.mFeet.x == 10, "Actor did not settle at the snapshot");
        check(motion.advance({ 15, 0, 0 }, 0, 1, .01, .05, 128).mReset && motion.mFeet.x == 15,
            "Actor interpolated across travel");
        check(motion.advance({ 200, 0, 0 }, 0, 1, .01, .05, 128).mReset, "Actor interpolated a teleport");
        for (const auto* path : { "meshes/characters/_male/idle.kf", "meshes/characters/_male/walkforward.kf",
                 "meshes/characters/_male/walkfastforward.kf", "meshes/characters/_male/walkturnleft.kf",
                 "meshes/characters/_male/walkturnright.kf", "meshes/creatures/horse/forward.kf",
                 "meshes/creatures/rat/forward.kf", "meshes/creatures/rat/fastforward.kf",
                 "meshes/creatures/rat/handtohandforward.kf", "meshes/creatures/rat/handtohandfastforward.kf",
                 "meshes/characters/_male/onehandattackright.kf", "meshes/characters/_male/handtohandattackleft.kf",
                 "meshes/characters/_1stperson/handtohandattackright.kf", "meshes/creatures/rat/handtohandattackpower.kf" })
        {
            Nif::LocomotionClip motionClip;
            motionClip.load(load(path), "bip01");
            const auto& clip = motionClip.mClip;
            if (std::string_view(path).ends_with("forward.kf"))
            {
                const bool rat = std::string_view(path).starts_with("meshes/creatures/rat/");
                check(motionClip.mStride > (rat ? 0.f : 50.f), std::string("Missing authored stride in ") + path);
                const auto& root = *motionClip.mRoot;
                check(motionClip.sample(root, 0, glm::mat4(1.f))
                        == motionClip.sample(root, clip.mDuration * .9f, glm::mat4(1.f)),
                    "Walking applied root motion twice");
            }
            bool animated = false;
            for (const auto& [name, channel] : clip.mTracks)
            {
                const auto first = clip.sample(channel, 0, glm::mat4(1.f));
                const auto later = clip.sample(channel, clip.mDuration * .37f, glm::mat4(1.f));
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 4; ++j)
                        check(std::isfinite(first[i][j]) && std::isfinite(later[i][j]), "Invalid clip matrix");
                check(first == clip.sample(channel, clip.mDuration, glm::mat4(1.f)), "Clip loop");
                animated |= first != later;
            }
            check(animated, "Static actor clip");
        }
        Nif::ActorClip death;
        death.load(load("meshes/characters/_male/idleanims/deathidle.kf"));
        check(death.mTracks.contains("bip01 pelvis"), "Missing death pose");
        const auto* emperor = records.find("oblivion.esm:0x23f2e");
        check(emperor && emperor->mArrays.at("SymmetricShapeWeights").size() == 50
                && emperor->mArrays.at("AsymmetricShapeWeights").size() == 30,
            "NPC face coefficients");
        const auto face = load("meshes/characters/imperial/headhuman.nif");
        for (const auto& record : face->mRecords)
        {
            const auto* mesh = dynamic_cast<const Nif::NiGeometry*>(record.get());
            if (!mesh || mesh->mSkin.empty() || mesh->mData.empty())
                continue;
            const auto& vertices = mesh->mData->mVertices;
            const auto skin = Nif::describeSkin(mesh->mSkin.get(), vertices.size());
            check(!skin.mBones.empty() && !skin.mInfluences.empty(), "Face weights");
            auto tri = vfs.get(VFS::Path::NormalizedView("meshes/characters/imperial/headhuman.tri"));
            std::vector<glm::vec3> positions;
            for (const auto& v : vertices)
                positions.emplace_back(v[0], v[1], v[2]);
            check(Nif::matchesNeutralMesh(*tri, positions, 1736), "Head topology mismatch");
            tri->seekg(0);
            const auto shapes = Nif::readExpressions(*tri, positions.size());
            check(shapes.contains("BMP") && shapes.contains("Sad") && shapes.at("Aah").size() == positions.size(),
                "TRI phonemes and emotions");
            const auto lip = Nif::readLipTrack(*vfs.get(VFS::Path::NormalizedView(
                "sound/voice/oblivion.esm/imperial/f/charactergen_chargenmain_00032b03_1.lip")));
            check(lip.mFirst == -8 && lip.mFrames.size() == 61 && lip.sample(0)[2] > 0.9f
                    && lip.sample(3)[2] == 0, "LIP interpolation and end of speech");
            return;
        }
        throw std::runtime_error("Missing stock head");
    }

    void testInstalled(const std::filesystem::path& path, const std::filesystem::path& dir)
    {
        Network::Content::Config config;
        config.mContent = { path };
        config.mCell = "ImperialDungeon01";
        config.mArchives = { "Oblivion - Meshes.bsa", "Oblivion - Voices1.bsa", "Oblivion - Voices2.bsa" };
        auto session = Network::Content::loadWorld(config);
        const auto& world = *session.worldContent();
        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
        VFS::Manager vfs;
        Files::Collections files({ path.parent_path() });
        config.mArchives.push_back("Oblivion - Textures - Compressed.bsa");
        VFS::registerArchives(&vfs, files, config.mArchives, true, {}, &encoder.getStatelessEncoder());

        Resource::NifFileManager models(&vfs, &encoder.getStatelessEncoder());
        Resource::ImageManager images(&vfs, 0);
        for (const auto id : { 0x492eau, 0x492ebu, 0x492ecu })
        {
            const auto item = std::ranges::find(world.mPlacements, id, &EsmLoader::Placement::mId);
            check(item != world.mPlacements.end(), "Missing effect placement");
            const VFS::Path::Normalized mesh("meshes/" + std::string(item->mModel.value()));
            const auto file = models.get(mesh);
            const auto source = Resource::buildSceneModel(file, mesh, images);
            check(bool(source), "Could not import dust model");
            auto instance = source->instantiate();
            check(Resource::bindParticleSequence(*instance, *file, "Forward"), "Missing dust emitter keys");
            bool emitted = false;
            for (int frame = 0; frame < 180 && !emitted; ++frame)
                for (auto& channel : instance->mControllers)
                {
                    auto& node = instance->mScene.mNodes.at(channel.mIndex);
                    channel.mSample(node, frame / 60.f, frame / 60., glm::dmat4(1.));
                    emitted |= !node.mParticles->empty();
                }
            check(emitted, "Dust sequence produced no particles");
        }

        const auto& records = *session.scripts()->mRecords;
        const auto& replies = records.collection("INFO");
        const auto& hello = replies.at("oblivion.esm:0x4ea44");
        const auto& reply = replies.at("oblivion.esm:0x4ea45");
        const auto& goodbye = replies.at("oblivion.esm:0x5144a");
        check(reply.mArrays.at("PreviousTopicIds").at(0) == hello.mFields.at("TopicId")
                && reply.mArrays.at("ChoiceTopicIds").at(0) == goodbye.mFields.at("TopicId")
                && goodbye.mArrays.at("PreviousTopicIds").at(0) == reply.mFields.at("TopicId"),
            "Missing incoming or outgoing dialogue links");
        const auto& skills = records.collection("SKIL");
        check(skills.size() == 21, "Missing Oblivion skills");
        const auto& playerRecord = records.collection("NPC_").at("oblivion.esm:0x7");
        for (const auto& [id, skill] : skills)
        {
            const auto& fields = skill.mFields;
            const auto& name = std::get<std::string>(fields.at("SkillName"));
            check(skill.mType->isA("TES4SkillRecord") && fields.at("SkillIndex") == fields.at("ActorValue")
                    && fields.at("EditorId") == LuaV2::Value("Skill" + name) && playerRecord.mFields.contains(name),
                "Inconsistent skill keys for " + id);
            for (const auto* key : { "Description", "Icon", "ApprenticeMessage", "JourneymanMessage",
                     "ExpertMessage", "MasterMessage" })
                check(!std::get<std::string>(fields.at(key)).empty(), "Missing skill text for " + id);
            if (name == "Athletics")
                check(fields.at("GoverningAttribute") == LuaV2::Value(4.) && fields.at("Specialization") == LuaV2::Value(0.)
                        && std::abs(std::get<double>(fields.at("UseValue1")) - .03) < .0001
                        && std::abs(std::get<double>(fields.at("UseValue2")) - .04) < .0001,
                    "Incorrect Athletics data");
        }
        const auto& data = *world.mTes4;
        testActorAssets(vfs, records);
        check(world.mRecords == session.scripts()->mRecords, "Server catalog was reloaded");
        const auto interior = describeInterior(world, records);
        check(interior.mLights.size() == 19
                && std::ranges::all_of(interior.mLights,
                    [](const auto& light) { return light.mLight.mRadius > 0 && std::isfinite(light.mLight.mRadius); }),
            "Missing model-less light or invalid light radius");
        const auto lightById = [&](unsigned id) -> const EsmLoader::Interior::Source& {
            const auto it = std::ranges::find(interior.mLights, id, &EsmLoader::Interior::Source::mId);
            check(it != interior.mLights.end(), "Missing prison light");
            return *it;
        };
        const auto& daylight = lightById(0x387d0);
        const auto& fill = lightById(0x9806f);
        check(daylight.mCastShadows && daylight.mConeDegrees == 90 && daylight.mFalloff == 1
                && daylight.mLight.mRadius == 600 && daylight.mFade == 1,
            "Lost shadowed spotlight parameters");
        // Short DATA records omit the exponent. A longer DATA record supplies it explicitly.
        check(lightById(0x3e422).mFalloff == .02f, "Lost authored light falloff");
        check(fill.mFade == .8f && fill.mConeDegrees == 0 && !fill.mCastShadows && fill.mFalloff == 1,
            "Lost point light parameters");
        check(interior.mFogClipDistance == 3000 && interior.mDirectionalFade == 1, "Lost interior light settings");
        check(interior.mAmbient[0] == (data.mLighting.ambient & 255) / 255.f && interior.mAmbient[3] == 1,
            "Invalid ambient conversion");
        check(data.mKey == "oblivion.esm:0x1fbb9", "Prison identity");
        check(!data.mDisplayName.empty() && data.mLighting.ambient != 0, "Interior metadata");
        check(data.mReferences.size() == 467 && data.mOtherChildren.at(ESM4::REC_PGRD) == 1, "Stock child inventory");
        check(world.mDoors.size() == 11 && world.mPortals.size() == 4, "Stock door inventory");
        check(world.mDoors.at(0x1fc44).mAttributes.contains("Locked"), "Gate lock");
        const auto wall = world.scenery(0x1fc41, records);
        check(wall && wall->mKind == LuaV2::Kind::Activator && wall->mRecord == "record:oblivion.esm:0x25e12",
            "Wall activator record");
        check(!world.mGeometry.empty(), "No headless collision entries");
        const auto network = world.mPathgrid;
        check(network && network->mLinks.at(0x3e31c) == std::vector<std::size_t>{ 151 }, "Missing TES4 PGRL");
        const auto openGrid = network->routingGrid({});
        const auto closedGrid = network->routingGrid({ 0x3e31c });
        check(closedGrid->mPoints.size() + 1 == openGrid->mPoints.size()
                && closedGrid->mEdges.size() < openGrid->mEdges.size(),
            "Disabled point retained its edges");
        for (const auto& edge : closedGrid->mEdges)
            check(edge.first < closedGrid->mPoints.size() && edge.second < closedGrid->mPoints.size(), "Bad edge remap");
        Physics::Scene isolated({}, network);
        check(isolated.hasLinkedPathPoints(0x3e31c) && !isolated.hasLinkedPathPoints(0), "Wrong link capability");
        const auto original = isolated.navigation();
        check(isolated.setLinkedPathPointsEnabled(0x3e31c, false), "Failed to block path");
        const auto blocked = isolated.navigation();
        check(blocked != original && isolated.setLinkedPathPointsEnabled(0x3e31c, false)
                && isolated.navigation() == blocked && isolated.setLinkedPathPointsEnabled(0x3e31c, true)
                && isolated.navigation() != blocked,
            "Path toggles failed to invalidate routes on change");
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
        testJump(session);
        testOpening(session);
        testPassage(session);
        verifyPrison(session, Network::Content::loadWorld(config, &vfs), { dir / "prison", config });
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
        testMovementSpeeds();
        testActorData();
        testAuthoredCollision();
        testDynamics();
        testPlugins(dir);
        testGameIsolation(dir / "games");
        testSession(dir);
        if (argc == 2)
            testInstalled(argv[1], dir);
        std::cout << "Interior checks passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
