#include "physicsparity/prediction.hpp"
#include <components/misc/vector.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <components/esm3/landrecorddata.hpp>
#include <components/esmloader/cellcollision.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/morrowindrecords.hpp>
#include <components/navigation/navigator.hpp>
#include <components/network/actorprotocol.hpp>
#include <components/network/content.hpp>
#include <components/network/inventorysave.hpp>
#include <components/network/prediction.hpp>
#include <components/network/presentationclock.hpp>
#include <components/network/regionstream.hpp>
#include <components/network/sessionscripts.hpp>
#include <components/network/worldprotocol.hpp>
#include <components/physics/characterworld.hpp>
#include <components/resource/collisionshape.hpp>
#include <components/resource/collisionshapemanager.hpp>
#include <components/resource/colladacollision.hpp>

#include <sstream>
#include <components/sqlite3/db.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <thread>

namespace
{
    using namespace Network;

    Physics::Body box(unsigned id, Physics::Point center, Physics::Point halfExtents)
    {
        auto shape = std::make_shared<Resource::CollisionShape>();
        shape->mRoot = Physics::Box{ halfExtents };
        return { id, std::move(shape), { center } };
    }

    void require(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void verifyActorMotionUpdates()
    {
        LuaV2::World world;
        const auto actor = world.put({ .mId = "walker", .mKind = LuaV2::Kind::NPC, .mParent = "cell:yard",
            .mRotation = { 0.2f, 0.3f, 0 }, .mAttributes = { { "Label", std::string("Walker") } } });
        world.sendChanges([](const auto&, bool) {});
        const auto inbox = world.observe();
        auto expected = actor->mState;
        const auto check = [&](std::initializer_list<std::string_view> keys, bool dirty) {
            world.updateActorMotion(actor, expected.mPosition, expected.mRotation.mZ, expected.mInertia,
                expected.mRecovery, expected.mGrounded);
            require(actor->mState == expected, "Motion update changed unrelated actor state");
            require(inbox->mEvents.size() == keys.size(), "Unexpected motion event count");
            std::size_t i = 0;
            for (auto key : keys)
            {
                const auto& event = inbox->mEvents[i++];
                require(event.mType == LuaV2::World::Event::Type::Property && event.mObject == actor && event.mKey == key,
                    "Motion update changed property notification order");
            }
            inbox->mEvents.clear();
            unsigned sent = 0;
            world.sendChanges([&](const auto& state, bool removed) {
                require(!removed && state == expected, "Stale motion snapshot");
                ++sent;
            });
            require(sent == unsigned(dirty), "Unexpected motion replication count");
        };
        expected.mPosition = { 4, 5, 6 };
        expected.mRotation.mZ = 1;
        expected.mGrounded = true;
        check({ "Position", "Rotation", "Transform", "IsGrounded" }, true);
        check({}, false);
        expected.mRotation.mZ = 2;
        check({ "Rotation", "Transform" }, true);
        expected.mInertia.mX = 10;
        expected.mRecovery.mAttempts = 1;
        check({}, true);
    }

    void verifySceneCollision()
    {
        const VFS::Path::NormalizedView name("meshes/scene.dae");
        const auto check = [&](bool authored, float z) {
            std::ostringstream xml;
            xml << R"(<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
                <asset><up_axis>Z_UP</up_axis></asset>
                <library_geometries><geometry id="mesh"><mesh>
                <source id="pos"><float_array id="xyz" count="9">-2 -2 0 2 -2 0 0 2 0</float_array>
                <technique_common><accessor source="#xyz" count="3" stride="3">
                <param name="X" type="float"/><param name="Y" type="float"/><param name="Z" type="float"/>
                </accessor></technique_common></source>
                <vertices id="verts"><input semantic="POSITION" source="#pos"/></vertices>
                <triangles count="1"><input semantic="VERTEX" source="#verts" offset="0"/><p>0 1 2</p></triangles>
                </mesh></geometry></library_geometries>
                <library_visual_scenes><visual_scene id="scene"><node id="visible">
                <instance_geometry url="#mesh"/></node>)";
            if (authored)
                xml << R"(<node id="parent"><translate>0 0 2</translate><node id="collision" name="Collision">
                    <translate>0 0 3</translate><instance_geometry url="#mesh"/></node></node>)";
            xml << R"(</visual_scene></library_visual_scenes>
                <scene><instance_visual_scene url="#scene"/></scene></COLLADA>)";
            std::istringstream data(xml.str());
            const auto shape = Resource::loadColladaCollision(name, data);
            if (!shape || !shape->mRoot)
                throw std::runtime_error("No scene collision geometry at expected Z " + std::to_string(z));
            if (shape->mCollisionBox.mCenter.z() != z)
                throw std::runtime_error("Scene collision center expected Z " + std::to_string(z)
                    + ", got " + std::to_string(shape->mCollisionBox.mCenter.z()));
            const auto& mesh = *std::get<std::shared_ptr<const Physics::TriangleMesh>>(*shape->mRoot);
            require(mesh.mTriangles.size() == 1 && mesh.mVertices.size() == 3 && mesh.mVertices[0].z() == z,
                "Scene collision triangle selection changed");
            Physics::Scene scene({ { 1, shape, {} } });
            auto hit = scene.rayCast({ 0, 0, 10 }, { 0, 0, -10 });
            require(hit && std::abs(hit->mPosition.mZ - z) < 0.001f, "Incorrect transformed scene collision");
        };
        check(false, 0);
        check(true, 5);
    }

    void verifyCollisionGeometry()
    {
        using namespace Physics;
        const Resource::Heightfield land{ 3, 2, 8, { 0, 0, 0, 0, 4, 0 }, true };
        const auto mesh = land.triangulate();
        require(mesh.mTriangles == decltype(mesh.mTriangles){ { 0, 1, 4 }, { 0, 4, 3 }, { 1, 2, 4 }, { 2, 5, 4 } },
            "Terrain diagonal order changed");
        auto terrain = std::make_shared<Resource::CollisionShape>();
        terrain->mRoot = land;
        Scene terrainScene({ { 1, terrain, {} } });
        for (float x : { 4.f, 12.f })
        {
            const auto hit = terrainScene.rayCast({ x, 4, 10 }, { x, 4, -10 });
            require(hit && std::abs(hit->mPosition.mZ - 2) < 0.0001f, "Terrain surface changed");
        }

        const auto check = [](Resource::CollisionChild::Shape shape, float top) {
            auto geometry = std::make_shared<Resource::CollisionShape>();
            geometry->mRoot = std::move(shape);
            Scene scene({ { 3, geometry, {} }, { 4, geometry, { { 20, 0, 0 } }, 2 } });
            const auto first = scene.getBounds(scene.handle(3));
            const auto second = scene.getBounds(scene.handle(4));
            require(first && second && std::abs(first->mMax.mZ - top) < 0.0001f
                    && std::abs(second->mMax.mZ - 2 * top) < 0.0001f,
                "Instance scaling changed primitive height or axis");
        };
        check(Sphere{ 2 }, 2);
        check(Box{ { 2, 3, 4 } }, 4);
        check(Capsule{ 2, 10 }, 5);
        check(Cylinder{ 2, 10 }, 5);

        auto source = std::make_shared<Physics::TriangleMesh>();
        source->mVertices = { { 0, 0, 0 }, { 4, 0, 0 }, { 0, 4, 0 } };
        source->mTriangles.push_back({ 0, 1, 2 });
        auto compound = std::make_shared<Resource::CollisionShape>();
        compound->mChildren.push_back({ source, glm::scale(glm::mat4(1.f), glm::vec3(-1, 1, 1)), { 2, 1, 1 }, 42 });
        compound->mAnimatedShapes.emplace(42, 0);
        Scene scene({ { 5, compound, {} } });
        require(scene.rayCast({ -5, 1, 10 }, { -5, 1, -10 }) && !scene.rayCast({ 5, 1, 10 }, { 5, 1, -10 }),
            "Reflected child transform lost its scale or orientation");
    }

    void verifySceneQueries()
    {
        using namespace Physics;
        Geometry geometry{ box(1, { 0, 0, -1 }, { 16, 16, 1 }), box(2, { 0, 0, 5 }, { 3, 3, 1 }) };
        geometry[0].mLayer = Layer::Terrain;
        geometry[1].mLayer = Layer::Door;
        Scene scene(geometry);
        const auto floor = scene.handle(1);
        const auto door = scene.handle(2);
        const Point from{ 0, 0, 12 };
        const Point to{ 0, 0, -4 };
        const auto compare = [&](const std::optional<Hit>& hit, const Query& original) {
            const auto reference = scene.cast(original);
            require(hit && reference && hit->mBody == door && hit->mBodyId == reference->mBodyId
                    && hit->mNormal == reference->mNormal && hit->mFraction == reference->mFraction
                    && hit->mPosition == reference->mPosition,
                "New scene cast diverged from the expected hit");
        };
        compare(scene.rayCast(from, to), { from, to });
        compare(scene.rayCast(from, to, {}, true), { from, to, 0, 0, false, false, nullptr, true });
        compare(scene.sphereCast(from, to, 1), { from, to, 1 });
        compare(scene.capsuleCast(from, to, { 1, 4 }), { from, to, 1, 4 });
        compare(scene.cylinderCast(from, to, { 1, 4 }), { from, to, 1, 4, false, true });
        compare(scene.findSupport(from, Cylinder{ 1, 4 }, 16), { from, to, 1, 4, false, true });
        const auto swept = scene.shapeCast(from, to, Box{ { 1, 1, 1 } });
        require(swept && swept->mBody == door && std::abs(swept->mFraction - 5.f / 16) < 0.0001f,
            "Box cast returned the wrong surface");
        require(!scene.rayCast(from, from) && !scene.sphereCast(from, from, 1), "Stationary cast hit");
        QueryFilter filter{ Layer::Terrain | Layer::Door, door };
        const auto ignored = scene.rayCast(from, to, filter);
        const auto terrain = scene.sphereCast(from, to, 1, { Layer::Terrain });
        require(ignored && terrain && ignored->mBody == floor && terrain->mBody == floor,
            "Ignored body or layer mask was discarded");
        filter.mAccept = [](std::uint32_t id) { return id != 1; };
        require(!scene.rayCast(from, to, filter, true), "Visual ray bypassed placement or handle filter");

        Scene tied({ box(7, {}, { 2, 2, 2 }), box(8, {}, { 2, 2, 2 }) });
        const auto closest = tied.cylinderCast(from, to, { 1, 4 });
        const auto reference = tied.cast({ from, to, 1, 4, false, true });
        require(closest && reference && closest->mBody == reference->mBody
                && closest->mFraction == reference->mFraction, "Equal-distance cast selection changed");
        const auto inside = tied.sphereCast({}, to, 1);
        const auto original = tied.cast({ {}, to, 1 });
        require(inside.has_value() == original.has_value()
                && (!inside || (inside->mFraction == original->mFraction && inside->mNormal == original->mNormal)),
            "Initial penetration behavior changed");

        auto mesh = std::make_shared<Physics::TriangleMesh>();
        mesh->mVertices = { { -4, -4, 0 }, { 4, -4, 0 }, { 0, 4, 0 } };
        mesh->mTriangles.push_back({ 0, 1, 2 });
        auto shape = std::make_shared<Resource::CollisionShape>();
        shape->mRoot = std::move(mesh);
        Scene triangle({ { 3, shape, {} } });
        const auto front = triangle.rayCast(from, to);
        const auto back = triangle.rayCast(to, from);
        require(front && back && front->mNormal.mZ > 0.99f && back->mNormal.mZ < -0.99f,
            "Triangle rays must hit both faces with a normal opposing the ray");

        const Point center{ 0, 0, 6.5f };
        const Sphere probe{ 1 };
        const auto contacts = scene.getContacts(center, probe);
        require(scene.overlap(center, probe) && scene.contactTest(center, probe, door)
                && !scene.contactTest(center, probe, floor) && !scene.overlap(center, probe, filter)
                && !contacts.empty() && contacts.front().mBody == door && contacts.front().mNormal.mZ > 0.99f
                && std::abs(contacts.front().mDepth - 0.5f) < 0.0001f
                && std::abs(contacts.front().mPosition.mZ - 6) < 0.0001f,
            "Contact depth, normal, surface or filtering changed");
        const auto bounds = scene.getBounds(door);
        require(bounds && bounds->mMin == Point{ -3, -3, 4 } && bounds->mMax == Point{ 3, 3, 6 },
            "Incorrect world-space bounds");
        scene.setEnabled(2, false);
        require(!scene.overlap(center, probe), "Disabled body returned a contact");
        scene.remove(2);
        require(!scene.getBounds(door) && !scene.contactTest(center, probe, door), "Removed body returned a contact");
        try
        {
            scene.capsuleCast(from, to, { 2, 1 });
        }
        catch (const std::invalid_argument&)
        {
            return;
        }
        throw std::runtime_error("Invalid capsule accepted");
    }

    void verifyBodyHandles()
    {
        const Physics::Geometry geometry{ box(0, { 0, 0, 10 }, { 2, 2, 2 }),
            box(0xffffffffu, { 12, 0, 10 }, { 2, 2, 2 }) };
        Physics::Scene scene(geometry);
        const Physics::Scene other(geometry);
        const auto first = scene.handle(0);
        const auto second = scene.handle(0xffffffffu);
        require(first && second && first != second && !scene.handle(123), "Invalid scene handle allocation");
        require(!scene.placement({}) && !other.placement(first) && !scene.placement(other.handle(0)),
            "Cross-scene handle alias");
        const auto ray = scene.cast({ { 0, 0, 18 }, { 0, 0, 4 } });
        const auto visual = scene.castInteraction({ 12, 0, 18 }, { 12, 0, 4 });
        require(ray && ray->mBody == first && ray->mBodyId == 0 && visual && visual->mBody == second
                && visual->mBodyId == 0xffffffffu,
            "Hit identity replaced an external placement ID");
        scene.setEnabled(0, false);
        require(scene.placement(first) == 0, "Temporarily disabled body lost identity");
        scene.setTransform(0, { { 10, 0, 10 } });
        scene.setEnabled(0, true);
        require(scene.handle(0) == first, "Transformed body lost identity");
        scene.remove(0);
        require(!scene.placement(first) && !scene.handle(0) && scene.placement(second) == 0xffffffffu,
            "Removing a body broke handle lifetime");
    }

    void verifyInteractionMeshCache()
    {
        unsigned loads = 0;
        std::weak_ptr<const Resource::CollisionShape> lastMesh;
        const auto load = [&](const Resource::CollisionShape& body) -> std::shared_ptr<const Resource::CollisionShape> {
            ++loads;
            if (body.mFileName.value() == "meshes/wall.nif")
                return {};
            auto mesh = box(1, {}, { 1, 1.5f, 1 }).mShape;
            lastMesh = mesh;
            return mesh;
        };
        const auto cached = EsmLoader::cacheInteractionMeshes(load);
        const auto makeCell = [](const char* path) {
            auto source = std::make_shared<Resource::CollisionShape>();
            source->mFileName = VFS::Path::Normalized(path);
            source->mRoot = Physics::Box{ { 1, 4, 1 } };
            Physics::Geometry geometry;
            for (unsigned i = 1; i <= 100; ++i)
                geometry.push_back({ i, source, { { 0, i * 20.f, 0 } }, i % 2 == 0 ? 2.f : 1.f });
            return geometry;
        };
        const auto checkRay = [](const Physics::Scene& cell, unsigned i) {
            const float y = i * 20.f + 2;
            return cell.hasInteractionLineOfSight({ -8, y, 0 }, { 8, y, 0 }, 0);
        };

        // Each cell loads its own movement shapes, even for the same model.
        Physics::Scene first(makeCell("Meshes\\Shelf.NIF"), {}, {}, cached);
        Physics::Scene second(makeCell("meshes/shelf.nif"), {}, {}, cached);
        require(loads == 0, "Creating cells eagerly loaded interaction geometry");
        require(!first.castInteraction({ 0, 22, 5 }, { 0, 22, -5 }), "Placed on an invisible collision hull");
        const auto surface = first.castInteraction({ 0, 42, 5 }, { 0, 42, -5 });
        require(surface && std::abs(surface->mPosition.mZ - 2.f) < 0.01f && surface->mNormal.mZ > 0.99f,
            "Did not hit the scaled visual surface");
        require(!first.castInteraction({ 0, 42, 5 }, { 0, 42, -5 }, [](auto id) { return id != 2; }),
            "Hidden placement surface intercepted the ray");
        for (unsigned i = 1; i <= 100; ++i)
            require(checkRay(first, i) == (i % 2 != 0), "Interaction mesh scale leaked across placements");
        require(checkRay(second, 1) && !checkRay(second, 2) && checkRay(first, 1),
            "Cell transforms affected shared geometry");
        require(loads == 1, "Identical models loaded multiple interaction meshes");

        Physics::Scene wall(makeCell("meshes/wall.nif"), {}, {}, cached);
        require(!checkRay(wall, 1) && !checkRay(wall, 2) && loads == 2, "Missing mesh result was not cached");
        const auto otherWorld = EsmLoader::cacheInteractionMeshes(load);
        {
            Physics::Scene separate(makeCell("meshes/shelf.nif"), {}, {}, otherWorld);
            require(!checkRay(separate, 2) && loads == 3, "Interaction mesh cache leaked between content sets");
            require(!lastMesh.expired(), "A scaled placement lost its source geometry");
        }
        require(lastMesh.expired(), "Unloaded cell retained unused interaction geometry");
        Physics::Scene reloaded(makeCell("meshes/shelf.nif"), {}, {}, otherWorld);
        require(checkRay(reloaded, 1) && loads == 4, "Expired geometry was not reloaded on demand");
    }

    void verifyRotatingCollision()
    {
        Physics::Scene scene({ box(1, { 0, 0, 60 }, { 2, 50, 60 }) });
        const Physics::Transform closed{ { 0, 0, 60 } };
        const float halfAngle = std::sqrt(0.5f);
        const Physics::Transform open{ { 0, 0, 60 }, { 0, 0, -halfAngle, halfAngle } };
        const Physics::Query camera{ { -60, 30, 100 }, { 60, 30, 100 }, 5 };
        const Physics::Query player{ { -60, 30, 60 }, { 60, 30, 60 }, 16, 120, false, true };
        require(scene.cast(camera) && scene.cast(player), "Closed door did not block movement and camera");

        const auto middle = Physics::interpolate(closed, open, 0.5f);
        const Physics::Occupant actor{ { 30, 30, 0 }, { 10, 120 } };
        require(!scene.overlaps(1, closed, actor) && scene.overlaps(1, middle, actor)
                && !scene.overlaps(1, open, actor),
            "The middle of a rotation did not detect an obstruction");
        scene.setTransform(1, middle, false);
        const auto hit = scene.cast(camera);
        require(hit && hit->mPosition.mX > 15, "Camera collision stayed at the closed angle");
        scene.setTransform(1, open);
        require(!scene.cast(camera) && !scene.cast(player), "Open doorway retained a phantom collider");
        require(scene.cast({ { 30, -40, 60 }, { 30, 40, 60 } }).has_value(), "Open leaf lost its collision");
    }

    void verifyDoorMotion(WorldSession& world, WorldSession& other)
    {
        const auto& graph = world.graph();
        const auto door = graph->find("3");
        const auto navigation = graph->mNavigation("cell:Physics", {});
        const Physics::Query throughDoor{ { -10, 0, 80 }, { 10, 0, 80 } };
        const Physics::Query middle{ { -10, 50, 80 }, { 10, 50, 80 } };
        require(graph->mCast(throughDoor).has_value(), "Missing closed door");
        graph->setOpen(door, true);
        const auto start = door->mState;
        require(start.mMotion && graph->mCast(throughDoor), "Door collision jumped straight to open");
        world.stepKinematics(0.5);
        require(!graph->mCast(throughDoor) && graph->mCast(middle), "Collision missed the intermediate pose");
        require(navigation && graph->mNavigation("cell:Physics", {}) == navigation, "Swing invalidated navigation");
        require(makeObjectDelta(start, door->mState, "", world.motionTime()).empty(), "Per-frame door update");
        const auto snapshot = readObjectUpdate(makeObjectUpdate(door->mState, false, "", false, world.motionTime()));
        require(snapshot && snapshot->mState.mMotion && snapshot->mState.mMotion->sample(0) == 0.5f
                && snapshot->mState.mMotion->sample(0.25) == 0.75f,
            "A late joiner did not continue the current swing");

        graph->setOpen(door, false);
        world.stepKinematics(0.25);
        require(door->mState.mMotion && door->mState.mMotion->sample(world.motionTime()) == 0.25f
                && graph->mCast(throughDoor),
            "Reversing the door changed speed or jumped to an endpoint");
        world.stepKinematics(0.25);
        require(!door->mState.mMotion, "Reverse did not finish");

        graph->put({ .mId = "blocker", .mKind = LuaV2::Kind::NPC, .mParent = "cell:Physics",
            .mPosition = { 0, 65, 33 } });
        graph->setOpen(door, true);
        world.stepKinematics(0.5);
        const auto blocked = door->mState;
        require(blocked.mMotion && blocked.mMotion->mPaused && graph->mCast(throughDoor), "Door crossed an actor");
        const auto paused = readObjectUpdate(makeObjectDelta(start, blocked, "", world.motionTime()));
        require(paused && paused->mState.mMotion && paused->mState.mMotion->sample(10) == blocked.mMotion->mFrom,
            "Blocked pose was not replicated");
        world.stepKinematics(1);
        require(blocked == door->mState, "Blocked door drifted");
        graph->remove("blocker");
        world.stepKinematics(0.05);
        require(door->mState.mMotion && !door->mState.mMotion->mPaused
                && std::abs(door->mState.mMotion->sample(world.motionTime()) - blocked.mMotion->mFrom - 0.05f) < 1e-5f,
            "Door failed to resume at the original speed");
        world.stepKinematics(1);
        require(!door->mState.mMotion && !graph->mCast(throughDoor) && other.graph()->mCast(throughDoor),
            "Door did not settle independently of other worlds");
        require(graph->mNavigation("cell:Physics", {}) != navigation, "Settled door retained stale navigation");
    }

    void verifyCharacterSupport()
    {
        Physics::Scene scene({ box(73, { 0, 0, -1 }, { 32, 32, 1 }) });
        const Physics::Cast cast = [&](const Physics::Query& query) { return scene.cast(query); };
        Physics::CharacterSettings settings;
        settings.mRadius = 1;
        settings.mHeight = 4;
        const Physics::SweepWorld world(cast, settings, {});
        const auto floor = scene.handle(73);
        const auto hit = world.sweep({ 0, 0, 3 }, { 0, 0, 1 });
        require(hit.mObject == floor && hit.mFraction < 1, "Sweep discarded scene body identity");
        Physics::CharacterMotion motion{ .mPosition = { 0, 0, 1 }, .mIsOnGround = true };
        Physics::moveCharacter(world, settings, motion, { 1, 0, 0 }, 1.f / 60);
        require(motion.mIsOnGround && motion.mStandingOn == floor, "Character lost standing body identity");
        scene.remove(73);
        require(!scene.placement(motion.mStandingOn), "Standing body survived removal");

        // An elevated travel marker on sloping terrain needs clearance at the uphill edge of the hull.
        auto hill = box(74, { 0, 0, -8 }, { 256, 256, 8 });
        hill.mTransform.mRotation[0] = std::sin(0.07f);
        hill.mTransform.mRotation[3] = std::cos(0.07f);
        Physics::Scene hillside({ hill });
        const Physics::Cast terrain = [&](const Physics::Query& query) { return hillside.cast(query); };
        settings.mRadius = 29.28f;
        settings.mHeight = 120;
        const Physics::SweepWorld slope(terrain, settings, {});
        const auto spawn = slope.findSpawn({ 0, 0, 146 }, true);
        const Physics::Point center{ 0, 0, spawn.mZ + settings.mHeight / 2 };
        require(spawn.mX == 0 && spawn.mY == 0 && spawn.mZ > 2 && slope.supported(spawn)
                && !terrain({ center, center, settings.mRadius, settings.mHeight, true, true }),
            "Travel failed to settle a clear, supported cylinder at the marker");
    }

    void verifyStepSettings(const Physics::Cast& cast)
    {
        Physics::CharacterSettings settings;
        const Physics::SweepWorld scene(cast, settings, {});
        const auto climb = [&] {
            Physics::CharacterMotion motion{ .mPosition = { -200, 32, 33 }, .mIsOnGround = true };
            Physics::moveCharacter(scene, settings, motion, { 0, 640, 0 }, 0.05f);
            return motion.mPosition;
        };
        // A 20-unit riser with only 26 units of headroom needs the partial upward sweep.
        const auto normal = climb();
        require(normal.y() > 63 && std::abs(normal.z() - 53) < 0.1, "Low ceiling prevented a legal step");
        settings.mStepUp = 10;
        require(climb().y() < 40, "Ignored reduced step height");
        settings.mStepUp = 34;
        settings.mHeight = 130;
        require(climb().y() < 40, "Tall actor passed through a low ceiling");
        settings.mHeight = 120;
        settings.mRadius = 8;
        require(climb().y() > 63, "Narrow actor failed a legal step");
        const auto descend = [&] {
            Physics::CharacterMotion motion{ .mPosition = { -200, 100, 53 }, .mIsOnGround = true };
            Physics::moveCharacter(scene, settings, motion, { 0, 640, 0 }, 0.05f);
            return motion;
        };
        require(std::abs(descend().mPosition.z() - 33) < 0.1, "Actor did not follow a descending step");
        settings.mStepDown = 5;
        require(!descend().mIsOnGround, "Actor snapped down a ledge beyond its step limit");

        // A 45 degree surface falls on opposite sides of these slope limits.
        const Physics::Cast slope
            = [](const Physics::Query&) { return Physics::Hit{ {}, { 0, 0.7071f, 0.7071f }, 0.5f }; };
        const Physics::SweepWorld ramp(slope, settings, {});
        require(ramp.supported({}), "A 45 degree slope should be walkable by default");
        settings.mMaxSlope = 40;
        require(!ramp.supported({}), "Ignored configured slope limit");
        require(ramp.groundContact({}) == Physics::GroundContact::Steep, "A steep slope lost ground contact");
        Physics::CharacterMotion actor{ .mIsOnGround = true };
        Physics::moveCharacter(ramp, settings, actor, {}, static_cast<float>(movementSeconds));
        require(!actor.mIsOnGround && !actor.mIsOnSlope, "Distant steep terrain caught the extended step-down sweep");
        Physics::moveCharacter(ramp, settings, actor, {}, static_cast<float>(movementSeconds));
        require(actor.mIsOnGround && actor.mIsOnSlope && actor.mInertia.z() < 0,
            "Close steep contact should preserve sliding inertia");
    }

    void verifyLedgeContacts()
    {
        using namespace Physics;
        // A vertical face shares an edge with the top of a platform. Reverse the
        // triangle order to exercise both choices of first contact.
        for (const bool reverse : { false, true })
        {
            auto mesh = std::make_shared<TriangleMesh>();
            mesh->mVertices = { { -100, -100, 0 }, { 100, -100, 0 }, { 100, 50, 0 }, { -100, 50, 0 },
                { 100, 50, -40 }, { -100, 50, -40 } };
            mesh->mTriangles = { { 0, 1, 2 }, { 0, 2, 3 }, { 3, 2, 4 }, { 3, 4, 5 } };
            if (reverse)
                std::ranges::reverse(mesh->mTriangles);
            auto platform = std::make_shared<Resource::CollisionShape>();
            platform->mRoot = std::move(mesh);
            const Scene scene({ { 1, platform, {} }, box(2, { 0, 0, -210 }, { 500, 500, 10 }) });
            const Cast cast = [&](const Query& query) { return scene.cast(query); };
            const CharacterSettings settings{ .mExtraSteps = true };
            const SweepWorld world(cast, settings, {});
            for (int y = 35; y < 64; ++y)
                require(world.supported({ 0, static_cast<float>(y), 1 }), "Rim masked the platform top");

            for (int rate : { 30, 60, 120 })
            {
                CharacterMotion actor{ .mPosition = { 0, 0, 1 }, .mIsOnGround = true };
                int takeoffs = 0;
                int landings = 0;
                for (int i = 0; i < 2 * rate; ++i)
                {
                    const bool before = actor.mIsOnGround;
                    const Misc::Vec3f input(0, i < rate ? 150.f : 0.f, 0);
                    moveCharacter(world, settings, actor, characterVelocity(actor, input, 0, 0), 1.f / rate);
                    if (actor.mPosition.y() < 64)
                        require(actor.mIsOnGround && !actor.mIsOnSlope, "Walking along the rim triggered a fall");
                    if (actor.mPosition.y() > 66 && actor.mPosition.z() > -198)
                        require(!actor.mIsOnGround, "Real drop retained ground contact");
                    takeoffs += before && !actor.mIsOnGround;
                    landings += !before && actor.mIsOnGround;
                }
                require(takeoffs == 1 && landings == 1 && std::abs(actor.mPosition.z() + 199) < 0.01f,
                    "Walking off a platform did not produce one fall and landing");
            }
        }
    }

    Misc::Vec3f verifyPrediction(WorldSession world, int fps, unsigned latency, float forward)
    {
        return PhysicsParity::verifyPrediction(std::move(world), fps, latency, forward, [](WorldSession&, bool) {});
    }

    void verifyRecovery(const LuaV2::MovementService& rules)
    {
        // Cylinder overlaps the left face of the wall at X=118 by two units.
        const Physics::Point feet{ 104, 0, 33 };
        const LuaV2::Movement push{ .mRight = 1 };
        const auto idle = rules.simulate({}, movementSeconds, feet, {});
        const auto away = rules.simulate({ .mRight = -1 }, movementSeconds, feet, {});
        const auto active = rules.simulate(push, movementSeconds, feet, {});
        require(idle && idle->mX == 0 && !idle->mRecovery.mAttempts && away && away->mX < 0
                && !away->mRecovery.mAttempts, "Recovery pushed an idle or separating actor");
        require(active && active->mX <= -1.99 && active->mRecovery == Physics::RecoveryState{ 1, feet },
            "Embedded actor failed to recover toward free space");
        Physics::Scene gap({ box(1, { 120, 0, 120 }, { 2, 150, 100 }),
            box(2, { 82, 0, 120 }, { 2, 150, 100 }) });
        const Physics::Cast cast = [&](const Physics::Query& query) { return gap.cast(query); };
        const Physics::CharacterSettings settings;
        const Physics::SweepWorld collision(cast, settings, {});
        const auto opposite = collision.sweep({ 104, 0, 93 }, { 90, 0, 93 });
        require(opposite.mObject == gap.handle(2) && std::abs(opposite.mEndPos.x() - 100) < 0.01f,
            "Departure from a wall bypassed an obstruction beyond it");

        const Physics::RecoveryState capped{ Physics::RecoveryState::maxAttempts, feet };
        const auto stopped = rules.simulate(push, movementSeconds, feet, {}, {}, capped);
        const auto moved = rules.simulate(push, movementSeconds, { 104, 20, 33 }, {}, {}, capped);
        require(stopped && stopped->mRecovery == capped && moved && moved->mRecovery.mAttempts == 1,
            "Recovery did not respect the attempt and distance limits");

        LuaV2::World replica(false);
        const auto node = replica.put({ .mId = "actor:999", .mKind = LuaV2::Kind::Actor, .mPosition = feet });
        auto changed = node->mState;
        changed.mRecovery = capped;
        const auto full = readObjectUpdate(makeObjectUpdate(changed, false, ""));
        const auto delta = readObjectUpdate(makeObjectDelta(node->mState, changed, "", 0), &replica);
        require(full && delta && full->mState.mRecovery == capped && delta->mState.mRecovery == capped,
            "Recovery history was lost in replication");
        Prediction predicted(999, feet);
        predicted.advance(rules, movementSeconds, push, [](auto) { return 1; });
        require(std::abs(predicted.position().x() - feet.mX - active->mX) < 0.001,
            "Prediction did not use shared recovery");
        predicted.reconcile(rules, { .mId = 999, .mRecovery = capped }, feet);
        require(std::abs(predicted.position().x() - feet.mX - stopped->mX) < 0.001,
            "Prediction replay ignored the accepted recovery history");
    }

    void verifySwimLevel()
    {
        LuaV2::World world;
        auto records = std::make_shared<LuaV2::RecordCatalog>();
        records->insert({ &LuaV2::MorrowindRecords::Race, "test", "", "",
            { { "MaleHeight", 1.25 }, { "FemaleHeight", 0.8 } } });
        world.mRecords = records;
        world.mGameSettings["fswimheightscale"] = 0.9;
        const auto cell = world.put({ .mId = "cell:Water", .mKind = LuaV2::Kind::Cell });
        LuaV2::ObjectState actor{ .mKind = LuaV2::Kind::Actor, .mParent = "cell:Water",
            .mAttributes = { { "Race", std::string("test") }, { "Scale", 1.5 } } };
        require(!LuaV2::swimLevel(world, actor, 120), "Dry cell reported a swim level");
        cell->mState.mAttributes = { { "WaterLevel", 20.0 }, { "HumanoidHeight", 100.0 } };
        const auto check = [&](float expected) {
            const auto level = LuaV2::swimLevel(world, actor, 120);
            require(level && std::abs(*level - expected) < 0.001, "Incorrect rendered swim height");
        };
        check(-148.75f);
        actor.mAttributes["Female"] = true;
        check(-88);
        world.mGameSettings["fswimheightscale"] = 0.5;
        check(-40);
    }

    void verifyWaterEntry()
    {
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Water";
        content->mWaterLevel = 0.f;
        content->mEnvironment["HumanoidHeight"] = 133.0;
        content->mGeometry = { box(1, { 0, 0, -304 }, { 512, 512, 4 }) };
        WorldSession world({}, DoorState{}, {}, std::make_shared<LuaV2::Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings = { { "fminwalkspeed", 100.0 }, { "fmaxwalkspeed", 100.0 },
            { "fbaserunmultiplier", 1.5 }, { "fswimheightscale", 0.9 }, { "fswimrunbase", 1.0 },
            { "fswimrunathleticsmult", 0.0 } };
        SessionScripts runtime(world);
        const auto node = graph.put({ .mId = "actor:999", .mKind = LuaV2::Kind::Actor, .mParent = "cell:Water" });
        Physics::Point feet{ 0, 0, -75 };
        Physics::Point inertia;
        const auto step = [&](LuaV2::Movement input) {
            const auto delta = runtime.movement().simulate(input, movementSeconds, feet, inertia, node->mState.mId);
            require(delta && !delta->mGrounded, "Water entry incorrectly grounded the player");
            feet.mY += static_cast<float>(delta->mY);
            feet.mZ += static_cast<float>(delta->mZ);
            inertia = delta->mInertia;
        };
        step({ .mForward = 1, .mPitch = -1.5f });
        require(feet.mZ == -75 && inertia.mZ < 0, "Unsupported partial immersion allowed swimming");
        for (int i = 0; i < 45; ++i)
            step({});
        require(feet.mZ < -119.7f && feet.mZ > -127 && inertia.mZ == 0, "Water entry failed to arrest the fall");
        const float surface = feet.mZ;
        for (int i = 0; i < 10; ++i)
            step({ .mForward = 1, .mPitch = 1.5f });
        require(feet.mZ < surface - 10, "Submerged actor could not dive");
        for (int i = 0; i < 40; ++i)
            step({ .mForward = 1, .mPitch = -1.5f });
        require(feet.mZ < -119.7f && feet.mZ > -122 && inertia.mZ == 0, "Swam above the rendered waterline");
    }

    unsigned damageNotices(const LuaV2::World& graph, std::uint32_t player, bool interrupt)
    {
        unsigned count = 0;
        for (const auto& event : graph.mReplication.mOutgoing)
        {
            if (event.mName != "Numidium.Damage")
                continue;
            require(event.mPlayer == "player:" + std::to_string(player), "Damage feedback leaked to other players");
            require(std::get<bool>(event.mArguments.at(0)) == interrupt, "Wrong damage interruption policy");
            ++count;
        }
        return count;
    }

    void verifyEnvironmentalDamage(bool standing)
    {
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Arena";
        content->mDoorPosition.pos[0] = -64; // Place the player at x=0, within the wall's contact margin.
        content->mGeometry = { box(601, { 0, 0, -4 }, { 512, 512, 4 }) };
        LuaV2::ObjectState floor{ .mId = "601", .mKind = LuaV2::Kind::Activator, .mParent = "cell:Arena",
            .mRecord = "record:hotfloor", .mPosition = { 0, 0, -4 }, .mNetworkId = 601 };
        content->mInventory.mRecords[floor.mRecord] = floor;
        content->mInventory.mPlaced.push_back(floor);
        auto wall = floor;
        wall.mId = "602";
        wall.mNetworkId = 602;
        wall.mPosition = { 20.1f, 0, 64 };
        wall.mRecord = "record:hotwall";
        content->mGeometry.push_back(box(602, wall.mPosition, { 4, 256, 64 }));
        content->mInventory.mRecords[wall.mRecord] = wall;
        content->mInventory.mPlaced.push_back(wall);
        content->mScripts.mRecords = { "hotfloor", "hotwall" };
        content->mScripts.mScripts["main"] = standing ? R"(begin main
            hotfloor->HurtStandingActor 60
            hotwall->HurtStandingActor 120
        end)" : R"(begin main
            hotwall->HurtCollidingActor 60
            hotfloor->HurtCollidingActor 120
        end)";
        WorldSession world({}, DoorState{}, {}, std::make_shared<LuaV2::Bundle>(), {}, content);
        world.startObjects();
        SessionScripts runtime(world, SessionMode::Private);
        world.prepareSpawn(runtime.movement());
        const auto* player = world.createCharacter(AccountId::generate(), "Walker");
        world.addPlayer(*player);
        runtime.initializePlayer(player->mCharacter);
        auto& graph = *world.graph();
        const auto& state = player->mActor;
        const auto actor = graph.find("actor:" + std::to_string(state.mId));
        graph.mActiveCells.insert(actor->mState.mParent);
        const auto step = [&] {
            const MovementIntent input{ state.mMovementSequence + 1, {} };
            world.stepPlayer(state.mId, input, runtime.movement(), movementSeconds);
            runtime.step(movementSeconds);
        };
        const auto health = [&] { return std::get<double>(actor->mState.mAttributes.at("Health")); };
        step();
        const auto before = health();
        step();
        require(std::abs(before - health() - 60 * movementSeconds) < 0.001,
            standing ? "Standing hazard did not apply its rate" : "Contact hazard did not apply its rate");
        require(damageNotices(graph, state.mId, false) == 1, "Continuous damage should coalesce nearby notifications");
        graph.setAttribute(actor, "GodMode", true, false);
        const auto protectedHealth = health();
        for (int i = 0; i < 10; ++i)
            step();
        require(health() == protectedHealth && damageNotices(graph, state.mId, false) == 1,
            "Protected actor received damage or feedback");
        graph.setAttribute(actor, "GodMode", false, false);
        for (int i = 0; i < 8; ++i)
            step();
        require(damageNotices(graph, state.mId, false) == 2, "Continuing hazard failed to renew damage feedback");
    }

    void verifyJumpAndLanding()
    {
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Arena";
        content->mGeometry = { box(1, { 0, 0, -4 }, { 512, 512, 4 }) };
        auto& inventory = content->mInventory;
        inventory.mActors["record:player"].mSkills["Acrobatics"] = 10;
        inventory.mSkillUse["Acrobatics"] = 0.2;
        inventory.mRecords["record:guard"] = { .mKind = LuaV2::Kind::NPC, .mRecord = "record:guard" };
        inventory.mActors["record:guard"].mSkills["Acrobatics"] = 5;
        auto& guard = inventory.mPlaced.emplace_back(inventory.mRecords.at("record:guard"));
        guard.mId = "10";
        guard.mNetworkId = 10;
        guard.mPosition = { 0, -300, 1 };
        guard.mParent = "cell:Arena";

        WorldSession world({}, DoorState{}, {}, std::make_shared<LuaV2::Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings = { { "fminwalkspeed", 100. }, { "fmaxwalkspeed", 100. }, { "fbaserunmultiplier", 1.5 },
            { "fjumpacrobaticsbase", 128. }, { "fjumpacromultiplier", 4. }, { "fjumpencumbrancebase", 0.5 },
            { "fjumpencumbrancemultiplier", 1. }, { "ffatiguebase", 1.25 }, { "ffatiguemult", 0.5 },
            { "ffatiguejumpbase", 5. }, { "ffatiguejumpmult", 4. } };
        SessionScripts runtime(world, SessionMode::Private);
        world.prepareSpawn(runtime.movement());
        const auto* player = world.createCharacter(AccountId::generate(), "Jumper");
        world.addPlayer(*player);
        const auto& state = player->mActor;
        const auto actor = graph.find("actor:" + std::to_string(state.mId));
        const auto guardNode = graph.find("10");
        graph.mActiveCells.insert(actor->mState.mParent);
        runtime.step(movementSeconds);
        graph.setAttribute(actor, "Acrobatics", 10., true);
        graph.setAttribute(actor, "Encumbrance", 0.5, true);
        const auto step = [&](bool jump) {
            const MovementIntent input{ state.mMovementSequence + 1, { .mJump = jump } };
            world.stepPlayer(state.mId, input, runtime.movement(), movementSeconds);
            runtime.step(movementSeconds);
        };
        const auto fatigue = [&] { return std::get<double>(actor->mPrivate.at("Fatigue")); };
        const auto progress = [&] { return std::get<double>(actor->mMechanics.at("Progress").at("Acrobatics")); };
        const auto health = [](const auto& node) { return std::get<double>(node->mState.mAttributes.at("Health")); };
        const auto land = [&] {
            for (int i = 0; i < 300 && !state.mGrounded; ++i)
                step(false);
            require(state.mGrounded && !actor->mPrivate.contains("Jumping"), "Landing did not clear jumping state");
        };
        const auto before = health(actor);
        const auto landings = [&] {
            return std::ranges::count_if(graph.mReplication.mOutgoing, [](const auto& event) {
                return event.mName == "Numidium.Sound3D" && std::get<std::string>(event.mArguments.at(1)) == "DefaultLand";
            });
        };
        const auto contactGap = [&](float drop) {
            const auto travel = actor->mState.mTravelSequence;
            graph.mAirborneSteps.push_back({ actor, travel, 0, static_cast<float>(movementSeconds), true, false, false });
            graph.mAirborneSteps.push_back({ actor, travel, -drop, static_cast<float>(movementSeconds), false, false, false });
            graph.mAirborneSteps.push_back({ actor, travel, 0, static_cast<float>(movementSeconds), false, true, false });
            runtime.step(movementSeconds);
        };
        graph.mAirborneSteps.push_back(
            { actor, actor->mState.mTravelSequence, -5, static_cast<float>(movementSeconds), false, true, false });
        runtime.step(movementSeconds);
        require(landings() == 0, "An initial contact played a landing without an airborne episode");
        contactGap(0.5f);
        require(landings() == 0, "A sub-clearance contact gap played a landing sound");
        contactGap(5.f);
        require(landings() == 1, "A genuine short fall did not play exactly one landing sound");
        const auto initial = fatigue();
        step(true);
        require(!state.mGrounded && fatigue() == initial - 7, "Takeoff did not charge load-adjusted jump fatigue");
        const auto jumpUse = progress();
        require(jumpUse > 0, "Jump earned no Acrobatics");
        const double expectedSpeed = (128 + std::pow(10. / 15, 4)) * 1.25 / 3 + 9.8 * 64 * (1. / 3 - movementSeconds);
        require(std::abs(state.mInertia.mZ - expectedSpeed) < 0.01, "Jump height did not use pre-takeoff stats");
        step(true);
        require(fatigue() == initial - 7 && progress() == jumpUse, "Jump input in midair counted as a second launch");
        land();
        require(health(actor) == before, "Normal jump caused fall damage");
        require(landings() == 2, "Jump did not produce exactly one additional landing sound");
        require(damageNotices(graph, state.mId, true) == 0, "Safe landing flashed the HUD");
        graph.setAttribute(actor, "Jump", 20., true);
        step(true);
        const auto rising = progress();
        land();
        require(health(actor) < before && progress() > rising && !actor->mState.mAttributes.contains("KnockedDown"),
            "Manageable impact did not grant landing experience");
        const auto injured = health(actor);
        require(damageNotices(graph, state.mId, true) == 1, "Landing failed to notify the injured player");
        graph.setAttribute(actor, "Jump", 30., true);
        step(true);
        land();
        require(health(actor) < injured && actor->mState.mAttributes.contains("KnockedDown"),
            "High jump did not damage and knock down the player");
        const auto after = health(actor);
        step(true);
        require(state.mGrounded && health(actor) == after, "Knockdown allowed a jump or repeated impact damage");

        const auto drop = [&] {
            auto falling = guardNode->mState;
            falling.mGrounded = false;
            falling.mPosition.mZ += 800;
            graph.put(std::move(falling));
            for (int i = 0; i < 200 && !guardNode->mState.mGrounded; ++i)
                runtime.step(movementSeconds);
            require(guardNode->mState.mGrounded, "Idle NPC did not land");
        };
        const auto start = health(guardNode);
        graph.setAttribute(guardNode, "SlowFall", 1., true);
        drop();
        require(health(guardNode) == start, "Slow Fall failed to protect NPC");
        graph.setAttribute(guardNode, "SlowFall", 0., true);
        drop();
        const double expected = (800 - 400 - 1.5 * 5) * 0.07 * 1.2 * (1 - 0.25 * 1.25);
        require(std::abs(start - health(guardNode) - expected) < 0.1 && guardNode->mState.mAttributes.contains("KnockedDown"),
            "NPC landing failed to use Acrobatics, fatigue and actual distance");
        require(damageNotices(graph, state.mId, true) == 2, "NPC damage or repeated contact flashed the player HUD");
    }

    void verifyInputBuffer(const LuaV2::MovementService& rules)
    {
        Prediction prediction(999, { -200, 32, 33 });
        unsigned sequence = 0;
        unsigned jumps = 0;
        const auto submit = [&](LuaV2::Movement input) {
            jumps += input.mJump;
            return ++sequence;
        };
        prediction.advance(rules, movementSeconds / 5, {}, submit);
        prediction.advance(rules, movementSeconds / 5, { .mJump = true }, submit);
        require(jumps == 0, "Input ran ahead of tick boundary");
        prediction.advance(rules, 2 * movementSeconds, {}, submit);
        require(sequence == 3 && jumps == 1, "Jump edge was lost or repeated during catch-up");
        prediction.advance(rules, movementSeconds / 5, { .mJump = true }, submit);
        prediction.cancelJump();
        prediction.advance(rules, 0.05, {}, submit);
        require(jumps == 1, "Input capture left a queued jump");

        Prediction corrected(999, { -200, 32, 33 });
        sequence = 0;
        const LuaV2::Movement walk{ .mForward = 1, .mRun = true };
        corrected.advance(rules, 4 * movementSeconds, walk, submit);
        const ActorState rejected{ .mId = 999, .mMovementSequence = 1, .mGrounded = true };
        corrected.reconcile(rules, rejected, { -200, 32, 33 });
        require(std::abs(corrected.position().y() - 64) < 0.01 && std::abs(corrected.position().z() - 53) < 0.1,
            "Correction did not replay exactly the unacknowledged step");
    }

    void verifyJump(WorldSession& world, const SessionScripts& server, const ActivePlayer& player)
    {
        const auto& actor = player.mActor;
        const auto start = actor.mZ;
        const MovementIntent jump{ actor.mMovementSequence + 1, { .mJump = true } };
        const auto airborne = world.stepPlayer(actor.mId, jump, server.movement(), 0.05);
        require(airborne && actor.mZ > start, "Jump did not leave the floor");
        const auto node = world.graph()->find("actor:" + std::to_string(actor.mId));
        require(node && std::abs(node->mState.mPosition.mZ - actor.mZ) < 1, "Graph lost actor height");
        for (int i = 0; i < 30; ++i)
            world.stepPlayer(actor.mId, {}, server.movement(), 0.05);
        require(std::abs(actor.mZ - start) <= 1 && actor.mInertia.mZ == 0 && actor.mGrounded,
            "Actor did not land without new input");
    }
}

namespace
{
    void verifyRegionStream()
    {
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = ESM::RefId::esm3ExteriorCell(-1, 0).serializeText();
        content->mGeometry = { box(1, { -128, 0, -4 }, { 128, 64, 4 }) };
        const auto key = ESM::RefId::esm3ExteriorCell(0, 0);
        auto& neighbor = content->mAdditionalCells[key];
        neighbor.mCellName = key.serializeText();
        neighbor.mGeometry = { box(2, { 128, 0, -4 }, { 128, 64, 4 }) };
        const auto west = "cell:" + content->mCellName;
        const auto east = "cell:" + neighbor.mCellName;
        RegionStream stream(content);
        require(stream.changed(1, west, 1, 0) && !stream.changed(1, west, 1, 0)
                && stream.changed(2, west, 1, 0) && stream.changed(1, east, -1, 0),
            "Repeated, multiplayer or reversed predictions were lost");
        stream.prune([](ActorId id) { return id == 1; });
        require(stream.changed(2, west, 1, 0), "A previous connection suppressed a prediction");

        stream.request({ { east, { west, east } } });
        const auto timeout = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < timeout)
        {
            auto ready = stream.take(east);
            if (ready.mScene)
            {
                require(ready.mGeometry.size() == 2 && !stream.take(east).mScene,
                    "Prepared region lost seam geometry or allowed two owners");
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        throw std::runtime_error("No prepared region arrived");
    }

    void verifyExteriorCrossing()
    {
        auto content = std::make_shared<EsmLoader::WorldContent>();
        const auto westId = ESM::RefId::esm3ExteriorCell(-1, 0);
        const auto eastId = ESM::RefId::esm3ExteriorCell(0, 0);
        content->mCellName = westId.serializeText();
        content->mLand = std::make_shared<ESM::LandRecordData>();
        // The first valid spawn is 64 units east of the anchor, still in the west cell.
        content->mDoorPosition.pos[0] = -96;
        content->mDoorPosition.pos[1] = 64;
        content->mGeometry = { box(1, { 0, 0, -4 }, { 512, 512, 4 }) };
        auto& east = content->mAdditionalCells[eastId];
        east.mCellName = eastId.serializeText();
        east.mGeometry = content->mGeometry;

        WorldSession world({}, DoorState{}, {}, {}, {}, content);
        world.startObjects();
        SessionScripts server(world);
        world.prepareSpawn(server.movement());
        const auto* player = world.createCharacter(AccountId::generate(), "Walker");
        world.addPlayer(*player);
        const auto& actor = player->mActor;
        const auto node = world.graph()->find("actor:" + std::to_string(actor.mId));
        const auto& navigation = world.graph()->mNavigation;
        const auto& cell = node->mState.mParent;
        const auto mesh = navigation(cell, { 33, 150 });
        require(mesh && mesh == navigation(cell, { 34, 152 }) && mesh != navigation(cell, { 41, 152 }),
            "Exterior navigation clearance did not share compatible meshes");
        LuaV2::ObjectState sized;
        sized.mBounds = { 33, 150 };
        const auto shape = world.graph()->characterSettings(sized);
        require(shape.mRadius == 33 && shape.mHeight == 150, "Navigation rounding leaked into collision");
        const auto walk = [&](LuaV2::Movement direction, int steps) {
            for (int i = 0; i < steps; ++i)
            {
                const MovementIntent intent{ actor.mMovementSequence + 1, direction };
                world.stepPlayer(actor.mId, intent, server.movement(), movementSeconds);
                server.step(movementSeconds);
            }
        };
        const auto checkCell = [&](const std::string& cell) {
            const auto key = "cell:" + cell;
            const auto& active = world.graph()->mActiveCells;
            require(active.size() == 1 && active.contains(key) && node->mState.mParent == key
                    && world.identity().mPositions.at(player->mCharacter).mCell == key,
                "Exterior crossing desynchronized actor, character and active cell");
        };
        require(actor.mX < 0 && actor.mY > 32, "Unexpected exterior spawn");
        walk({ .mRight = 1 }, 12);
        checkCell(east.mCellName);
        walk({ .mRight = -1 }, 12);
        checkCell(content->mCellName);
        walk({ .mForward = -1 }, 20);
        require(actor.mY >= 0 && actor.mY < 32, "Movement crossed into an unconfigured exterior");
        checkCell(content->mCellName);
    }

    void verifyPassageClearance()
    {
        const Physics::CharacterSettings settings{ .mRadius = 29.28f, .mHeight = 133 };
        Physics::Scene corridor({ box(2, { -32, 0, 64 }, { 8, 80, 64 }),
            box(3, { 32, 0, 64 }, { 8, 80, 64 }) });
        const Physics::Point center{ 0, 0, 68 };
        require(corridor.cast({ center, center, settings.mRadius, settings.mHeight, true, true })
                && !corridor.cast({ center, center, 16, 120, true, true })
                && !corridor.cast({ center, center, 20, 25, true, true }),
            "Passage did not respect individual body dimensions");
    }

    void verifyNavigation()
    {
        // Without a mesh the original graph search must still follow the bend and
        // never choose the disconnected node, even though it lies within the wander radius.
        auto grid = std::make_shared<Navigation::PathNetwork>();
        grid->mPoints = { { 0, 0, 0 }, { 0, 120, 0 }, { 200, 120, 0 }, { 200, 0, 0 } };
        grid->mEdges = { { 0, 1 }, { 1, 0 }, { 1, 2 }, { 2, 1 } };
        Physics::Scene scene({}, grid);
        const auto navigator = scene.navigation();
        const auto path = navigator->findRoute({}, { 200, 120, 0 });
        require(path.size() >= 3 && path[1] == Misc::Vec3f(0, 120, 0), "Missing pathgrid fallback");
        const auto unreachable = navigator->findRoute({}, { 200, 0, 0 });
        require(!unreachable.empty() && unreachable.back() == Misc::Vec3f(200, 120, 0),
            "Path crossed disconnected pathgrid components");
        require(navigator->wanderPoint({}, {}, 210, 0.99f) == Misc::Vec3f(0, 120, 0),
            "Wandering ignored connectivity or radius");

        // A directed link can bridge two otherwise disconnected mesh islands.
        const Physics::Geometry islands{ box(1, { -200, 0, -4 }, { 120, 120, 4 }),
            box(2, { 200, 0, -4 }, { 120, 120, 4 }) };
        const Misc::Vec3f start(-220, 0, 1);
        const Misc::Vec3f goal(220, 0, 1);
        Physics::Scene disconnected(islands);
        require(disconnected.navigation()->findRoute(start, goal).empty(), "Ignored disconnected mesh");
        auto bridge = std::make_shared<Navigation::PathNetwork>();
        bridge->mPoints = { { -150, 0, 1 }, { 150, 0, 1 } };
        bridge->mEdges = { { 0, 1 } };
        Physics::Scene connected(islands, bridge);
        {
            Navigation::TileQueue queue;
            Navigation::Agent actor;
            const auto step = [&] {
                queue.beginStep();
                return connected.navigation()->nextPoint(actor, start, goal, 100, 0.05f, false, &queue);
            };
            require(!step() && actor.mReaction == 0, "Cold route blocked or was treated as unreachable");
            const auto waitForSearch = [&] {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                while (actor.mReaction == 0 && std::chrono::steady_clock::now() < deadline)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    step();
                }
                require(actor.mReaction > 0, "Pending navigation never completed");
            };
            waitForSearch();
            require(!actor.mRoute.empty() && actor.mRoute.back().x() > 200, "Async route missed directed link");

            connected.setEnabled(2, false);
            require(!step() && actor.mRoute.empty(), "Kept a stale route during tile replacement");
            connected.setEnabled(2, true);
            require(!step(), "Reused pending tiles after invalidation");
            waitForSearch();
            require(!actor.mRoute.empty() && actor.mRoute.back().x() > 200, "Reused disabled geometry");
        }
        const auto crossed = connected.navigation()->findRoute(start, goal);
        require(!crossed.empty() && crossed.back().x() > 200, "Detour ignored directed pathgrid link");
        const auto reverse = connected.navigation()->findRoute(goal, start);
        require(reverse.empty() || reverse.back().x() > 0, "Reversed one-way pathgrid link");

        Navigation::Agent agent;
        const auto turn = navigator->nextPoint(agent, {}, { 200, 120, 0 }, 100, 0.05f, false);
        require(turn && *turn == path[1], "Did not advance past start of path");
        const auto steering
            = navigator->steer(agent, {}, std::numbers::pi_v<float>, { 200, 120, 0 }, 100, 0.05f, false);
        require(steering && steering->mVelocity.length2() == 0 && std::abs(steering->mYaw) > 2.5f,
            "Actor moved backward while turning to face a path");
        Navigation::Agent turning;
        const Navigation::SteeringSettings policy{ 29.28f, 180, 3, 6 };
        const auto initial = navigator->steer(turning, {}, 0, { 200, 120, 0 }, 100, 0.05f, false, nullptr, policy);
        require(initial && initial->mVelocity.length() <= 15.01f, "Path movement skipped the acceleration limit");
        turning.mSmoothedVelocity = { 0, 1 };
        const auto bend = navigator->steer(turning, {}, 0, { 200, 120, 0 }, 100, 0.05f, false, nullptr, policy);
        require(bend && (bend->mVelocity - Misc::Vec3f(0, 100, 0)).length() <= 30.01f,
            "Path velocity snapped to the next segment");
        require(scene.navigation() == navigator && scene.navigation({ .mRadius = 30 }) != navigator,
            "Navigation cache ignored actor size");
        const Physics::Query floor{ { 200, 0, 50 }, { 200, 0, -50 } };
        require(connected.canReachBody({ 80, 0, 100 }, 2, 101) == true, "Tested distance to pivot instead of surface");
        require(connected.canReachBody({ 200, 0, 102 }, 2, 101) == false, "Reached a distant surface");
        const Physics::Scene occluded({ box(1, { 0, 0, 100 }, { 5, 5, 5 }), box(2, { 50, 0, 100 }, { 2, 30, 30 }) });
        require(occluded.canReachBody({ 100, 0, 100 }, 1, 110) == false, "Reached through an obstruction");
        const Physics::Point surface{ 5, 0, 100 };
        require(occluded.canReachBody({ 100, 0, 100 }, 1, 90, {}, surface, 8) == false,
            "Client focus bypassed a nearer collider");
        const Physics::BodyFilter phase = [](std::uint32_t id) { return id != 2; };
        require(occluded.canReachBody({ 100, 0, 100 }, 1, 110, phase) == true, "Hidden body blocked activation");
        require(occluded.canReachBody({ 100, 0, 100 }, 1, 90, phase, surface, 8) == true,
            "Did not accept a visible face within the camera tolerance");
        require(occluded.canReachBody({ 100, 0, 100 }, 1, 80, phase, surface, 8) == false,
            "Client focus bypassed maximum reach");
        Physics::Query sweep{ { 100, 0, 100 }, { 25, 0, 100 }, 5, 20 };
        require(occluded.cast(sweep).has_value(), "Missing shared obstruction");
        sweep.mFilter = &phase;
        require(!occluded.cast(sweep), "Hidden body blocked a character sweep");
        connected.setEnabled(2, false);
        const auto disabled = connected.navigation()->findRoute(start, goal);
        require(!connected.cast(floor) && (disabled.empty() || disabled.back().x() < 0),
            "Disabled geometry still blocked physics or supported navigation");
        connected.setEnabled(2, true);
        const auto enabled = connected.navigation()->findRoute(start, goal);
        require(connected.cast(floor) && !enabled.empty() && enabled.back().x() > 200,
            "Re-enabled geometry was missing from physics or navigation");
        connected.remove(2);
        const auto afterRemoval = connected.navigation()->findRoute(start, goal);
        require(afterRemoval.empty() || afterRemoval.back().x() < 0, "Retained route to removed geometry");
        require(!disconnected.navigation()->nextPoint(agent, start, goal, 100, 0.05f, false),
            "Retained old route after changing scenes");
        Navigation::Obstacle obstacle;
        for (int i = 0; i < 35; ++i)
            obstacle.update(start, goal, 100, 0.05f);
        require(obstacle.isEvading() && obstacle.evasion().x() != 0, "Blocked actor never attempted evasion");
        require(Navigation::turnDelta(std::numbers::pi_v<float>, 100, 0.05f, true) < 0.5f, "Instant 180-degree turn");
    }

    // These fixtures advance a fixed number of 50 ms ticks as fast as possible.
    // Give the workers real tick time when an actor is waiting for a cold route.
    void stepMovement(SessionScripts& runtime, const LuaV2::ObjectPtr& actor)
    {
        const auto next = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
        runtime.step(0.05);
        if (actor->mNavigationAgent && actor->mNavigationAgent->mReaction == 0)
            std::this_thread::sleep_until(next);
    }

    void verifyLooseItemReach()
    {
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Workshop";
        content->mGeometry = { box(1, { 0, 0, 46 }, { 40, 40, 4 }), box(2, { 50, 0, 90 }, { 2, 50, 90 }) };
        int loads = 0;
        content->mItemBounds = [&](std::string_view) {
            ++loads;
            return Physics::Scene::LocalBounds{ { 0, 0, 10 }, { 6, 6, 10 }, { -6, -6, 0 } };
        };
        WorldSession world({}, DoorState{}, {}, {}, {}, content);
        world.startObjects();
        const auto& check = world.inventory().mInReach;
        LuaV2::ObjectState viewer{ .mId = "viewer", .mKind = LuaV2::Kind::Actor, .mParent = "cell:Workshop",
            .mPosition = { -100, 0, 0 } };
        // The ray to the visible face is clear, but the pivot is just inside the tabletop.
        LuaV2::ObjectState item{ .mId = "tool", .mParent = viewer.mParent, .mModel = "tool.nif",
            .mPosition = { 0, 0, 49.95f } };
        item.mStack.emplace();
        const Physics::Point face{ -6, 0, 60 };
        require(check(viewer, item, { 0, face }), "Table blocked a visible loose item");
        require(check(viewer, item, {}), "Unfocused pickup ignored the item's visible centre");
        viewer.mPosition.mX = 100;
        require(!check(viewer, item, { 0, face }), "Reached a tabletop item through a wall");

        viewer.mPosition = { -100, 0, -60 };
        world.graph()->mActivationDistance = 95 - viewer.mBounds.mRadius;
        require(check(viewer, item, { 0, face }), "Could not reach the near face of a loose item");
        viewer.mPosition.mX = -102;
        require(!check(viewer, item, { 0, face }), "Item bounds extended maximum pickup distance");
        require(!check(viewer, item, { 0, Physics::Point{ -10, 0, 60 } }), "Accepted a hit outside the item");
        world.inventory().mAlignPlacement(item);
        require(loads == 1, "Pickup and placement did not share cached model bounds");
    }

    void verifyCombatMovement()
    {
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Arena";
        content->mGeometry = { box(1, { 0, 0, -4 }, { 512, 512, 4 }) };
        auto& inventory = content->mInventory;
        inventory.mRecords["record:guard"] = { .mKind = LuaV2::Kind::NPC, .mRecord = "record:guard" };
        inventory.mActors["record:guard"].mSkills["Athletics"] = 50;
        auto& guard = inventory.mPlaced.emplace_back(inventory.mRecords.at("record:guard"));
        guard.mId = "10";
        guard.mNetworkId = 10;
        guard.mPosition = { 0, -400, 1 };
        guard.mParent = "cell:Arena";
        guard.mAttributes["Fight"] = 100.;

        WorldSession world({}, DoorState{}, {}, std::make_shared<LuaV2::Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["fminwalkspeed"] = 100.;
        graph.mGameSettings["fmaxwalkspeed"] = 100.;
        graph.mGameSettings["fbaserunmultiplier"] = 1.5;
        graph.mGameSettings["fathleticsrunbonus"] = 1.;
        SessionScripts runtime(world);
        world.prepareSpawn(runtime.movement());
        const auto* player = world.createCharacter(AccountId::generate(), "Target");
        world.addPlayer(*player);
        const auto actor = graph.find("actor:" + std::to_string(player->mActor.mId));
        const auto npc = graph.find("10");
        graph.mActiveCells.insert(actor->mState.mParent);

        const auto& position = npc->mState.mPosition;
        const auto& attributes = npc->mState.mAttributes;
        const auto post = position;
        double peakSpeed = 0;
        for (int i = 0; i < 20; ++i)
        {
            const auto previous = position;
            stepMovement(runtime, npc);
            peakSpeed = std::max(peakSpeed, std::hypot(position.mX - previous.mX, position.mY - previous.mY) / 0.05);
        }
        require(attributes.contains("Running") && std::get<bool>(attributes.at("Running")),
            "Combat approach did not select the run animation");
        require(std::abs(peakSpeed - 200) < 1, "Combat speed did not account for Athletics and game settings");

        graph.setAttribute(actor, "Dead", true, true);
        for (int i = 0; i < 100; ++i)
            stepMovement(runtime, npc);
        require(!std::get<bool>(attributes.at("Running")) && !npc->mMechanics.contains("ReturnTravel")
                && std::hypot(position.mX - post.mX, position.mY - post.mY) <= 32,
            "NPC failed to return after combat");
    }

    void verifyActorStairs()
    {
        // A narrow bevel joins the floor to the stair ramp. At creature speed a single
        // frame's sweep lands on the steep face and cannot see the walkable slope beyond it.
        auto mesh = std::make_shared<Physics::TriangleMesh>();
        mesh->mVertices = { { -180, -128, 0 }, { -180, 128, 0 }, { 0, -128, 0 }, { 0, 128, 0 },
            { 2, -128, 12 }, { 2, 128, 12 }, { 200, -128, 112 }, { 200, 128, 112 } };
        mesh->mTriangles = { { 0, 2, 3 }, { 0, 3, 1 }, { 2, 4, 5 }, { 2, 5, 3 }, { 4, 6, 7 }, { 4, 7, 5 } };
        auto ramp = std::make_shared<Resource::CollisionShape>();
        ramp->mRoot = mesh;
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Stairs";
        content->mGeometry = { { 1, ramp, {} } };
        const Physics::ActorBounds humanoid{ 29.28f, 133, 28.48f };

        WorldSession world({}, DoorState{}, {}, std::make_shared<LuaV2::Bundle>(), {}, content);
        world.startObjects();
        auto& graph = *world.graph();
        graph.mGameSettings["fminwalkspeed"] = 100.;
        graph.mGameSettings["fmaxwalkspeed"] = 100.;
        graph.mGameSettings["fbaserunmultiplier"] = 1.5;
        SessionScripts runtime(world);
        require(graph.mPinCell("Stairs", true), "Could not activate the stair cell");
        graph.mUpdateRegions();
        const auto& creature = graph.mNavigation("cell:Stairs", humanoid)->shape();
        require(creature.mRadius == 29.28f && creature.mHeight == 133, "Lost the creature's model bounds");
        for (const auto bounds : { Physics::ActorBounds{}, humanoid })
        {
            const auto& shape = graph.mNavigation("cell:Stairs", bounds)->shape();
            const Physics::SweepWorld sweeps(graph.castFor("cell:Stairs"), shape, {});
            Physics::CharacterMotion motion{ .mPosition = { -60, 0, 1 }, .mIsOnGround = true };
            for (int i = 0; i < 150; ++i)
                Physics::moveCharacter(sweeps, shape, motion, { 58.1f, 0, 0 }, 1.f / 60);
            require(motion.mPosition.x() > 60 && motion.mPosition.z() > 45, "Actor stalled at the foot of the stairs");
        }
    }

    void verifyActorPlacement()
    {
        using LuaV2::Kind;
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Deck";
        content->mGeometry = { box(1, { 0, 0, -4 }, { 512, 512, 4 }),
            box(2, { 0, 0, 76 }, { 64, 64, 4 }) };
        content->mWaterLevel = 40.f;
        content->mActorBounds = [](const auto& actor, const auto*) {
            return actor.mNetworkId == 12 || actor.mNetworkId == 16 ? Physics::ActorBounds{ 8, 32 } : actor.mBounds;
        };
        auto& inventory = content->mInventory;
        inventory.mRecords["record:guard"] = { .mKind = Kind::NPC, .mRecord = "record:guard" };
        inventory.mRecords["record:animal"] = { .mKind = Kind::Creature, .mRecord = "record:animal" };
        const auto place = [&](unsigned id, const char* record, Physics::Point position) -> auto& {
            auto& state = inventory.mPlaced.emplace_back(inventory.mRecords.at(record));
            state.mId = std::to_string(id);
            state.mNetworkId = id;
            state.mPosition = position;
            state.mParent = "cell:Deck";
            return state;
        };
        place(10, "record:guard", { 0, 0, 155 });
        place(11, "record:animal", { 220, 0, 125 });
        place(12, "record:animal", { 275, 0, 12 });
        place(16, "record:animal", { 275, 65, 10 });
        place(13, "record:animal", { 330, 0, 125 }).mAttributes["Flying"] = true;
        place(14, "record:guard", { -200, 0, 125 }).mAttributes["Disabled"] = true;
        place(15, "record:guard", { 600, 0, 100 });

        auto scripts = std::make_shared<LuaV2::Bundle>();
        scripts->mSources.push_back({ LuaV2::ScriptKind::Server, "placement.v2.lua", R"(
            local services = Numidium.Services
            local sim = services.SimulationService
            local game = Numidium.MorrowindServices
            assert(game and not Numidium.OblivionServices and table.isfrozen(game))
            assert(not services.MorrowindActorService and table.isfrozen(game.ActorService))
            assert(game.ActorService.Spawn == sim.Spawn and game.CombatService == services.CombatService)
            assert(services.ActorMovementService.AirborneStep == sim.AirborneStep)
            assert(services.AnimationService.AnimationMarker == sim.AnimationMarker)
            assert(services.ContactService.GetActorsTouching == sim.GetActorsTouching)
            local cell = services.WorldService:GetCell('Deck')
            local position = Numidium.Vector3.new(-350, 0, 135)
            local actor = game.ActorService:Spawn(cell, 'guard', position)
            assert(not services.NavigationService:HasLinkedPoints(actor))
            assert(not services.NavigationService:SetLinkedPathPointsEnabled(actor, false))
            assert(math.abs(actor.Position.Z - 1) < 0.1)
            local falling = sim:Spawn(cell, 'animal', position, false)
            assert(falling.Position.Z == position.Z)
            cell:SetAttribute('Falling', falling.Id, true)
        )", "test" });
        WorldSession world({}, DoorState{}, {}, scripts, {}, content);
        world.startObjects();
        SessionScripts runtime(world);
        auto& graph = *world.graph();
        require(graph.mPinCell("Deck", true), "Could not activate the placement cell");
        // Admission publishes this state before the first AI/physics tick.
        graph.mUpdateRegions();
        const auto guard = graph.find("10");
        require(guard->mState.mGrounded && std::abs(guard->mState.mPosition.mZ - 81) < 0.1f,
            "Initial placement missed the raised deck");
        require(graph.find("11")->mState.mGrounded && std::abs(graph.find("11")->mState.mPosition.mZ - 1) < 0.1f,
            "Creature was still falling in the first snapshot");
        // The water is 28 units deep at 12, just short of 90% of 32. Actor 16 is swimming.
        require(std::abs(graph.find("12")->mState.mPosition.mZ - 1) < 0.1f
                && graph.find("12")->mState.mBounds.mHeight == 32 && graph.find("16")->mState.mPosition.mZ == 10
                && graph.find("13")->mState.mPosition.mZ == 125 && graph.find("15")->mState.mPosition.mZ == 100,
            "Placement moved a swimming, flying or unsupported actor");
        const auto falling = std::get<std::string>(graph.find("cell:Deck")->mState.mAttributes.at("Falling"));
        require(graph.find(falling)->mState.mPosition.mZ == 135, "Overrode explicit airborne spawn");
        const auto disabled = graph.find("14");
        require(disabled->mState.mPosition.mZ == 125, "Placed a disabled actor");
        graph.setAttribute(disabled, "Disabled", false, true);
        guard->mState.mPosition.mZ = 150;
        guard->mState.mInertia.mZ = -30;
        graph.mUpdateRegions();
        require(disabled->mState.mGrounded && std::abs(disabled->mState.mPosition.mZ - 1) < 0.1f,
            "Newly enabled actor did not settle");
        require(guard->mState.mPosition.mZ == 150 && guard->mState.mInertia.mZ == -30,
            "Placement interfered with ongoing movement");
    }

    void verifyPresentationClock()
    {
        // The server sends four samples per second. Cross midnight between
        // samples and check that the sun moves on every rendered frame.
        constexpr double start = 86400 - 5;
        for (const int fps : { 30, 60, 144 })
        {
            PresentationClock clock;
            const double dt = 1.0 / fps;
            double previous = start;
            require(clock.advance({ 0, start, 30 }, 0), "Missing initial clock sample");
            for (int frame = 1; frame <= 2 * fps; ++frame)
            {
                const double time = (frame * 4 / fps) * 0.25;
                clock.advance({ time, start + time * 30, 30 }, dt);
                const double step = clock.renderedSeconds() - previous;
                require(step >= 23 * dt && step <= 37 * dt, "Stepped or reversed lighting at a clock update");
                require(clock.simulationSeconds() == time, "Rendering advanced the authoritative clock");
                require(std::abs(clock.renderedSeconds() - start - 30 * clock.renderedSimulationSeconds()) < 1e-8,
                    "Weather and sky clocks diverged");
                previous = clock.renderedSeconds();
            }
            require(std::abs(previous - (start + 60)) < 30 * dt, "Clock drifted across midnight");
        }

        PresentationClock clock;
        clock.advance({ 0, 100, 30 }, 0);
        for (int i = 0; i < 20; ++i)
            clock.advance({ 0, 100, 30 }, 0.02);
        const double before = clock.renderedSeconds();
        clock.advance({ 0.25, 107.5, 30 }, 0.02);
        require(clock.renderedSeconds() > before && clock.renderedSeconds() < before + 0.61,
            "Late sample snapped the sun backward");
        const double paused = clock.renderedSeconds();
        clock.advance({ 0.25, 107.5, 30 }, 0);
        require(clock.renderedSeconds() == paused, "Paused sky advanced");
        clock.advance({ 0.5, 115, 0 }, 0.02);
        clock.advance({ 1, 115, 0 }, 0.02);
        require(clock.renderedSeconds() == 115, "Zero time scale did not freeze the sky");
        clock.advance({ 1, 115, 0 }, 0.05);
        require(clock.renderedSimulationSeconds() > 0.5 && clock.renderedSeconds() == 115,
            "A frozen calendar must still animate weather while the simulation runs");
        clock.advance({ 1, 3715, 60 }, 0.02);
        clock.advance({ 1, 3715, 60 }, 0.1);
        require(clock.renderedSeconds() == 3721, "Clock failed to resume at the new rate");
        clock.advance({ 1, 7315, 60 }, 0.02);
        require(clock.renderedSeconds() == 7315, "Time skip was smeared across frames");
        for (int i = 0; i < 100; ++i)
            clock.advance({ 1, 7315, 60 }, 0.05);
        require(clock.renderedSeconds() == 7375, "Stopped server left the sky advancing indefinitely");
        clock.advance({ 0, 100, 30 }, 0.02);
        require(clock.renderedSeconds() == 100, "Clock retained the previous session");
    }

    void verifySimulationCheckpoints()
    {
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Clock";
        content->mGeometry = { box(1, { 0, 0, -4 }, { 512, 512, 4 }) };
        content->mScripts.mGlobals["random100"] = { 's', 0 };
        content->mEnvironment = { { "Region", std::string("Coast") }, { "Weather", 4.0 }, { "WeatherPeriod", 0.0 } };
        content->mScripts.mScripts["main"] = R"(begin main
            if ( Random100 == 0 )
                ModRegion "Coast" 0 0 0 0 100
                ChangeWeather "Coast" 1
            endif
            set Random100 to Random100 + 1
        end)";
        auto scripts = std::make_shared<LuaV2::Bundle>();
        scripts->mSources.push_back({ LuaV2::ScriptKind::Server, "clock.v2.lua", R"(
            local clock = Numidium.Services.TimeService
            assert(clock.GetRenderTime == nil)
            local observed = false
            clock.TimePassed:Connect(function(source, hours)
                assert(source == 'Rest' and hours == 0.5 and not clock:PassTime('Wait', 1))
                observed = true
            end)
            clock:Delay(0.75, function()
                assert(clock:PassTime('Rest', 0.5) and observed)
            end)
        )", "test" });
        WorldSession world({}, DoorState{}, {}, scripts, {}, content);
        WorldSave save{ "physics-tests", { { "clock.esm" }, "Clock" } };
        std::optional<WorldStore> store(std::in_place, save, world);
        world.startObjects();
        restoreInventories(store->data(), world);
        SessionScripts runtime(world, SessionMode::Private);
        world.prepareSpawn(runtime.movement());
        const auto account = AccountId::generate();
        const auto* player = world.createCharacter(account, "Walker");
        store->saveRoster(world, account);
        world.addPlayer(*player);
        runtime.initializePlayer(player->mCharacter);
        auto& graph = runtime.world();
        const auto clock = graph.find("simulation");
        const auto actor = "actor:" + std::to_string(player->mActor.mId);
        const auto& globals = graph.find(actor)->mMechanics.at("MWScript");
        runtime.step(0.25);
        const auto& sky = graph.find("cell:Clock")->mState.mAttributes;
        require(sky.at("Weather") == LuaV2::Value(4.) && sky.at("NextWeather") == LuaV2::Value(1.)
                && !sky.contains("WeatherPeriod") && sky.at("WeatherDeadline") == LuaV2::Value(21600.)
                && clock->mMechanics.at("Weather/coast").at("Rain") == LuaV2::Value(100.),
            "MWScript did not update the migrated regional forecast");
        graph.mSimulationDirty = false;
        runtime.step(0.25);
        require(!graph.mSimulationDirty && globals.at("var/random100") == LuaV2::Value(2.)
                && clock->mState.mAttributes.at("Seconds") == LuaV2::Value(0.5),
            "Routine clock and random updates should advance without forcing a save");
        runtime.step(0.25);
        require(graph.mAutosaveRequested && graph.mSimulationDirty
                && std::get<double>(clock->mState.mAttributes.at("Hour")) > 9.5,
            "Explicit time passage did not request a save");
        require(sky.at("Weather") == LuaV2::Value(1.) && !sky.contains("NextWeather"),
            "Time passage did not finish the weather transition");
        graph.mSimulationDirty = false;
        for (int i = 0; i < 17; ++i)
            runtime.step(0.25);
        require(!graph.mSimulationDirty, "Routine clock updates forced a five-second checkpoint");
        graph.mSimulationDirty = false;
        runtime.step(0.25);
        require(!graph.mSimulationDirty, "Routine updates forced a save after the checkpoint");
        store->saveChanges(world, true);
        store.reset();

        save.mConfig.mWorldId = world.identity().mId;
        WorldSession resumed({}, DoorState{}, {}, scripts, {}, content);
        WorldStore reopened(save, resumed);
        resumed.startObjects();
        restoreInventories(reopened.data(), resumed);
        const auto* returning = resumed.selectCharacter(account, player->mCharacter);
        require(returning != nullptr, "Lost character on checkpoint");
        resumed.addPlayer(*returning, false);
        require(restoreCharacterInventory(reopened.data(), resumed, *returning), "Lost character data on checkpoint");
        const auto& restoredTime = resumed.graph()->find("simulation")->mState.mAttributes;
        require(resumed.graph()->find(actor)->mMechanics.at("MWScript").at("var/random100") == LuaV2::Value(21.)
                && restoredTime.at("Hour") == clock->mState.mAttributes.at("Hour"),
            "Explicit checkpoint lost deferred clock or random state");
    }

    void verifySimulation()
    {
        auto content = std::make_shared<EsmLoader::WorldContent>();
        content->mCellName = "Test";
        content->mGeometry = { box(1, { 0, 0, -4 }, { 512, 512, 4 }), box(2, { 100, 0, 100 }, { 8, 70, 100 }) };
        content->mEnvironment = { { "Region", std::string("Test") }, { "Chance4", 100.0 } };
        auto& other = content->mAdditionalCells[ESM::RefId::stringRefId("Other")];
        other.mCellName = "Other";
        other.mEnvironment = { { "Region", std::string("TEST") }, { "Chance4", 100.0 } };
        other.mGeometry = { box(3, { 0, 0, -4 }, { 512, 512, 4 }) };
        content->mInventory.mRecords["record:critter"]
            = { .mKind = LuaV2::Kind::Creature, .mName = "Critter", .mRecord = "record:critter" };
        auto& creatures = content->mInventory.mContents["record:creatures"];
        creatures.mLeveled = true;
        creatures.mEntries.push_back({ "record:critter", 1, 1 });
        content->mInventory.mPlaced.push_back({ .mId = "9",
            .mKind = LuaV2::Kind::Activator,
            .mParent = "cell:Test",
            .mRecord = "record:creatures",
            .mPosition = { -300, -300, 1 },
            .mAttributes = { { "SpawnList", true } } });
        content->mInventory.mRecords["record:test"]
            = { .mKind = LuaV2::Kind::NPC, .mName = "Test", .mRecord = "record:test" };
        auto scripts = std::make_shared<LuaV2::Bundle>();
        scripts->mSources.push_back({ LuaV2::ScriptKind::Server, "simulation.v2.lua", R"(
            local services = Numidium.Services
            local clock = services.TimeService
            local sim = services.SimulationService
            local cell = services.WorldService:GetCell('Test')
            local time = clock:GetTime()
            assert(time.Year == 427 and time.Month == 8 and time.Day == 16)
            local weather = services.WeatherService
            local region = assert(weather:GetRegionWeather('test'))
            local profiles = weather:GetProfiles()
            assert(region.Current.RecordId == 'Rain' and #profiles == 10)
            if time.SimulationSeconds > 0 then
                assert(region.Next == profiles[2] and region.TransitionDuration == 3)
                assert(region.TransitionProgress > 0 and region.TransitionProgress < 1)
                cell:SetAttribute('RestoredWeather', true, true)
                return
            end
            weather.WeatherChanged:Connect(function(state)
                assert(state.RegionId == 'test')
                cell:SetAttribute('WeatherEvent', true, true)
            end)
            region:SetChances({Rain = 100})
            region:TransitionTo(profiles[2], 3)
            region:TransitionTo(profiles[3], 5)
            clock:SetTimeScale(60)
            local discarded = sim:Spawn(cell, 'test', Numidium.Vector3.new(-200, -200, 1))
            sim:Destroy(discarded)
            assert(not discarded.IsValid)
            local npc = sim:Spawn(cell, 'test', Numidium.Vector3.new(-200, 200, 1))
            npc:SetAttribute('Scripted', true)
            sim:SetPackage(npc, 'Travel', nil, Numidium.Vector3.new(220, 200, 1))
            assert(sim:PlayAnimation(npc, 'wave', 1, 0.25, 5))
            assert(not sim:PlayAnimation(npc, 'idle', 1, 0.1, 1))
            sim.AnimationMarker:Connect(function(id)
                assert(id == npc.Id)
                cell:SetAttribute('Markers', (cell:GetAttribute('Markers') or 0) + 1, true)
            end)
            local cancel = clock:Delay(0.1, function() cell:SetAttribute('Cancelled', true, true) end)
            cancel()
            clock:Delay(0.15, function()
                cell:SetAttribute('Fired', true, true)
                local leader = services.PlayerService:GetPlayers()[1].Actor
                local follower = sim:Spawn(cell, 'test', Numidium.Vector3.new(0, -160, 1))
                local animation = services.AnimationService
                assert(animation.GetAnimationKeys and not animation.GetAnimators and not leader.Animator)
                assert(not animation.SetFacePose and not animation.BlendMask)
                sim:LookAt(npc, leader)
                assert(npc:GetAttribute('LookTarget') == leader.Id)
                sim:LookAt(npc, nil)
                assert(not npc:GetAttribute('LookTarget'))
                assert(not pcall(function() sim:PlayVoice(npc, '../outside') end))
                sim:PlayVoice(npc, 'Vo/test.wav')
                assert(npc:GetAttribute('Voice') == nil)
                local rep = services.ReplicationService
                local players = services.PlayerService:GetPlayers()
                local first, second = players[1], players[2]
                local scopes = Numidium.Enum.ReplicationScope
                rep:SetAudience(npc, {first})
                assert(rep:CanInteract(first.Actor, npc) and not rep:CanInteract(second.Actor, npc))
                rep:SetVisibilityRule(npc, function(viewer)
                    return viewer.Actor:GetAttribute('Met') == true
                end)
                assert(not rep:CanInteract(first.Actor, npc))
                first.Actor:SetAttribute('Met', true)
                assert(rep:CanInteract(first.Actor, npc))
                rep:SetVisibilityRule(npc, nil)
                rep:SetAudience(npc, nil)
                rep:SetInstance(first, 'quest')
                assert(not rep:CanInteract(first.Actor, second.Actor))
                assert(rep:GetInstance(first) == 'quest')
                rep:SetInstance(first, nil)
                assert(rep:CanInteract(first.Actor, second.Actor))
                local copy = sim:Spawn(cell, 'test', Numidium.Vector3.new(220, -210, 1))
                rep:SetVariant(npc, first, copy)
                assert(rep:GetVariantId(npc, first) == copy.Id and not rep:GetVariantId(npc, second))
                assert(rep:CanInteract(first.Actor, copy) and not rep:CanInteract(first.Actor, npc))
                assert(rep:CanInteract(second.Actor, npc) and not rep:CanInteract(second.Actor, copy))
                assert(not rep:CanInteract(copy, npc))
                rep:SetVariant(npc, first, nil)
                assert(rep:CanInteract(first.Actor, npc) and not rep:CanInteract(first.Actor, copy))
                rep:SetVariant(npc, first, copy)
                rep:SetOwner(npc, first)
                npc:SetAttribute('Secret', 42, scopes.Owner)
                cell:SetAttribute('Copy', copy.Id, true)
                sim:SetPackage(follower, 'Follow', leader)
                cell:SetAttribute('Follower', follower.Id, true)
            end)
        )",
            "test" });
        WorldSession world({}, DoorState{}, {}, scripts, {}, content);
        WorldSave save{ "physics-tests", { { "simulation.esm" }, "Test" } };
        save.mConfig.mAdditionalCells.push_back("Other");
        std::optional<WorldStore> store(std::in_place, save, world);
        world.startObjects();
        restoreInventories(store->data(), world);
        SessionScripts runtime(world);
        world.prepareSpawn(runtime.movement());
        const auto cell = world.graph()->find("cell:Test");
        const auto clock = world.graph()->find("simulation");
        runtime.step(1);
        require(!clock->mState.mAttributes.contains("Seconds"), "Empty server advanced");
        const auto firstAccount = AccountId::generate();
        const auto secondAccount = AccountId::generate();
        const auto first = world.createCharacter(firstAccount, "One");
        const auto leaderId = first->mCharacter;
        store->saveRoster(world, firstAccount);
        world.addPlayer(*first);
        const auto second = world.createCharacter(secondAccount, "Two");
        store->saveRoster(world, secondAccount);
        world.addPlayer(*second);
        const auto npc = world.graph()->find(std::to_string(0xff000002u));
        require(npc != nullptr, "Missing travelling NPC");
        for (int i = 0; i < 40; ++i)
            stepMovement(runtime, npc);
        const auto& attributes = cell->mState.mAttributes;
        require(attributes.contains("Fired") && !attributes.contains("Cancelled"), "Simulation timers failed");
        require(attributes.contains("Markers") && std::get<double>(attributes.at("Markers")) == 1,
            "Animation marker missed or duplicated across players");
        require(std::get<double>(attributes.at("Weather")) == 4, "Region weather selection failed");
        require(attributes.contains("WeatherEvent") && attributes.at("NextWeather") == LuaV2::Value(1.)
                && world.graph()->find("cell:Other")->mState.mAttributes.at("Weather") == attributes.at("Weather"),
            "Weather did not propagate across the region");
        require(npc->mState.mPosition.mX > -110 && !npc->mState.mAttributes.contains("Animation"),
            "Travel package or animation expiry failed");
        require(!npc->mState.mAttributes.contains("Voice") && !npc->mState.mAttributes.contains("VoiceStart"),
            "Speech cue survived its replication window");
        auto& replication = world.graph()->mReplication;
        require(replication.mOutgoing.size() == 1 && replication.mOutgoing.front().mName == "Numidium.Voice",
            "Expected one transient voice event");
        const auto outsider = world.graph()->find("player:" + std::to_string(second->mActor.mId));
        require(!replication.project(npc->mState, outsider).mAttributes.contains("Secret"),
            "Private attribute reached another character");
        const auto variant = std::get<std::string>(attributes.at("Copy"));
        const auto route = world.graph()->mNavigation("cell:Test", {})->findRoute({ -200, 0, 1 }, { 240, 0, 1 });
        require(std::ranges::any_of(route, [](auto point) { return std::abs(point.y()) > 60; }),
            "Navigation did not route around the wall");
        const auto seconds = std::get<double>(clock->mState.mAttributes.at("Seconds"));
        require(clock->mState.mAttributes.at("TimeScale") == LuaV2::Value(60.), "Missing calendar rate");
        require(std::abs(seconds - 2) < 0.01, "Clock advanced once per player");
        const auto follower = world.graph()->find(std::get<std::string>(attributes.at("Follower")));
        const auto leader = world.graph()->find("actor:" + std::to_string(first->mActor.mId));
        world.graph()->mSimulationDirty = false;
        require(world.graph()->mTravel(leader, { "Other", { 0, 0, 1 } }), "Failed to transfer leader");
        require(world.graph()->mSimulationDirty, "Travel did not request a simulation save");
        runtime.step(0.05);
        require(follower->mState.mParent == "cell:Other" && npc->mState.mParent == "cell:Test",
            "Cell transfer did not preserve follower ownership");
        const auto spawn = world.graph()->find("9");
        const auto creature = std::get<std::string>(spawn->mPrivate.at("Spawned"));
        require(world.graph()->find(creature)->mState.mKind == LuaV2::Kind::Creature, "Leveled spawn failed");
        for (auto id : { first->mActor.mId, second->mActor.mId })
        {
            world.inventory().leave("actor:" + std::to_string(id));
            world.removePlayer(id);
            world.graph()->removePlayer("player:" + std::to_string(id));
        }
        runtime.step(0.05);
        require(world.graph()->mActiveCells.empty(), "Vacated region remained active");
        auto& airborne = world.graph()->find(variant)->mState;
        airborne.mPosition.mZ = 135;
        airborne.mInertia.mZ = -45;
        airborne.mGrounded = false;
        world.graph()->mSimulationDirty = true;
        store->saveChanges(world);
        store.reset();
        save.mConfig.mWorldId = world.identity().mId;
        WorldSession resumed({}, DoorState{}, {}, scripts, {}, content);
        WorldStore reopened(save, resumed);
        resumed.startObjects();
        restoreInventories(reopened.data(), resumed);
        SessionScripts restarted(resumed);
        const auto& forecast = resumed.graph()->find("simulation")->mMechanics.at("Weather/test");
        require(forecast.at("Queued") == LuaV2::Value(2.) && forecast.at("Rain") == LuaV2::Value(100.)
                && resumed.graph()->find("cell:Test")->mState.mAttributes.contains("RestoredWeather"),
            "Lost weather probabilities, transition or queue on reload");
        require(resumed.identity().mPositions.at(leaderId).mCell == "cell:Other",
            "Leader position was not saved with the follower");
        const auto restored = resumed.graph()->find(npc->mState.mId);
        const auto& policies = resumed.graph()->mReplication.mPolicies;
        require(resumed.graph()->find(variant) && policies.at(variant).mOwner == leaderId.toString()
                && policies.at(npc->mState.mId).mVariants.at(leaderId.toString()) == variant
                && policies.at(npc->mState.mId).mAttributes.at("Secret") == LuaV2::ReplicationScope::Owner,
            "Lost character-specific variant or attribute policy on reload");
        require(resumed.graph()->find(follower->mState.mId)->mState.mParent == "cell:Other",
            "Follower returned to original cell on restart");
        require(restored && restored->mState.mPosition == npc->mState.mPosition
                && std::get<double>(resumed.graph()->find("simulation")->mState.mAttributes.at("Seconds")) == seconds,
            "Lost actor or clock on reload");
        resumed.prepareSpawn(restarted.movement());
        resumed.addPlayer(*resumed.createCharacter(AccountId::generate(), "Returning"));
        resumed.graph()->mUpdateRegions();
        const auto& falling = resumed.graph()->find(variant)->mState;
        require(falling.mPosition.mZ == 135 && falling.mInertia.mZ == -45 && !falling.mGrounded,
            "Placement interrupted a saved fall");
        require(restored->mState.mGrounded == npc->mState.mGrounded, "Lost the saved ground contact");
        restarted.step(0.05);
        require(resumed.graph()->find(creature)
                && std::ranges::count_if(resumed.graph()->objects(),
                       [](const auto& entry) { return entry.second->mState.mKind == LuaV2::Kind::Creature; })
                    == 1,
            "Leveled spawn duplicated on resume");
        const auto animal = resumed.graph()->find(creature);
        resumed.graph()->setAttribute(animal, "Dead", true, true);
        resumed.graph()->setAttribute(animal, "InactiveSince", -300000.0, false);
        restarted.step(0.05);
        require(animal->mState.mAttributes.at("Disabled") == LuaV2::Value(true),
            "Corpse remained active after its disposal delay");
        restarted.step(0.3);
        const auto point = resumed.graph()->find("9");
        require(!resumed.graph()->find(creature) && point->mPrivate.at("Spawned") == LuaV2::Value(creature),
            "Spawn point failed to clean up a disabled creature during cooldown");
        resumed.graph()->setAttribute(point, "NextSpawn", 0., false);
        restarted.step(0.3);
        const auto replacement = std::get<std::string>(point->mPrivate.at("Spawned"));
        require(replacement != creature && resumed.graph()->find(replacement),
            "Expired spawn point did not repopulate");
        require(std::get<double>(resumed.graph()->find("cell:Test")->mState.mAttributes.at("Markers")) == 1,
            "Restoring a finished animation replayed its marker");
        for (int i = 0; i < 24; ++i)
            restarted.step(0.25);
        const auto& sky = resumed.graph()->find("cell:Test")->mState.mAttributes;
        require(sky.at("Weather") == LuaV2::Value(2.) && !sky.contains("NextWeather"),
            "Queued weather transition did not complete after the restart");
    }
}

void verifyPhysicsParity(bool trace);

void verifyPhysics()
{
    verifyPhysicsParity(false);
    verifyBodyHandles();
    verifyCharacterSupport();
    verifySceneQueries();
    verifyCollisionGeometry();
    verifyActorMotionUpdates();
    verifySceneCollision();
    verifyInteractionMeshCache();
    verifyLooseItemReach();
    verifyRegionStream();
    verifyExteriorCrossing();
    verifyPassageClearance();
    verifyNavigation();
    verifyActorPlacement();
    verifyActorStairs();
    verifyCombatMovement();
    verifyPresentationClock();
    verifySimulationCheckpoints();
    verifySimulation();
    const float yaw = std::numbers::pi_v<float> / 2;
    const auto packet = makeMovement({ 1, { .mForward = 1, .mYaw = yaw, .mPitch = -0.3f }, 3 });
    const auto decoded = readMovement(packet);
    require(decoded && decoded->mInput.mYaw == yaw && decoded->mInput.mPitch == -0.3f, "Lost facing");
    MovementQueue travel;
    travel.push(*decoded);
    travel.push({ 2, { .mForward = -1 }, 4 });
    require(travel.pending(2) && !travel.pending(3), "Activation waited for an unsubmitted movement");
    const auto arrival = travel.take(4);
    require(!travel.pending(2), "Applied movement kept activation pending");
    require(decoded->mTravelSequence == 3 && arrival && arrival->mSequence == 2 && !travel.take(4),
        "An input from before teleportation crossed into the destination");
    auto corrupt = packet;
    writeUnsigned(corrupt.data() + headerSize + 7, std::uint32_t{ 0x7fc00000 });
    require(!readMovement(corrupt), "Non-finite yaw admitted");
    writeUnsigned(corrupt.data() + headerSize + 7, std::uint32_t{ 0 });
    writeUnsigned(corrupt.data() + headerSize + 11, std::bit_cast<std::uint32_t>(2.f));
    require(!readMovement(corrupt), "Invalid pitch admitted");

    auto interior = std::make_shared<EsmLoader::WorldContent>();
    interior->mCellName = "Physics";
    auto& upper = interior->mAdditionalCells[ESM::RefId::stringRefId("Upper")];
    upper.mCellName = "Upper";
    upper.mGeometry = { box(6, { 0, 0, 196 }, { 400, 400, 4 }) };
    interior->mDoors[3] = { .mId = "3",
        .mKind = LuaV2::Kind::Door,
        .mParent = "cell:Physics",
        .mPosition = { 0, 0, 92 },
        .mNetworkId = 3 };
    interior->mDoors[7] = { .mId = "7",
        .mKind = LuaV2::Kind::Door,
        .mParent = "cell:Physics",
        .mPosition = { 75, 0, 33 },
        .mNetworkId = 7,
        .mAttributes = { { "Teleport", true } } };
    interior->mDoors[9] = { .mId = "9",
        .mKind = LuaV2::Kind::Door,
        .mParent = "cell:Physics",
        .mPosition = { 75, 0, 33 },
        .mNetworkId = 9 };
    interior->mPortals[7] = { "Upper", { 0, 0, 200 }, 0 };
    auto& catalog = interior->mInventory;
    catalog.mPlaced.push_back({ .mId = "8",
        .mKind = LuaV2::Kind::NPC,
        .mName = "Guide",
        .mParent = "cell:Physics",
        .mRecord = "record:guide",
        .mPosition = { 60, 0, 33 },
        .mNetworkId = 8,
        .mMorrowind = LuaV2::MorrowindActor{ .mBaseDisposition = 50, .mOffersTravel = true } });
    catalog.mActors["record:guide"].mTravel = { { "Upper", { 80, 0, 200 } }, { "Unloaded", {} } };
    catalog.mRecords["record:player"] = { .mKind = LuaV2::Kind::NPC, .mRecord = "record:player",
        .mMorrowind = LuaV2::MorrowindActor{} };
    catalog.mRecords["record:gold_001"] = { .mKind = LuaV2::Kind::Miscellaneous,
        .mName = "Gold",
        .mRecord = "record:gold_001",
        .mStack = LuaV2::ItemStack{} };
    interior->mDoorPosition.pos[2] = 32;
    interior->mGeometry = { box(1, { 0, 0, 28 }, { 400, 400, 4 }), box(2, { 120, 0, 120 }, { 2, 150, 100 }),
        box(3, { 0, 0, 92 }, { 1, 32, 60 }), box(4, { -200, 80, 42 }, { 60, 30, 10 }),
        box(5, { -200, 70, 182 }, { 60, 80, 3 }) };
    interior->mOpenDoors[3] = Physics::Transform{ { 0, 100, 92 } };
    auto scripts = std::make_shared<LuaV2::Bundle>();
    auto records = std::make_shared<LuaV2::RecordCatalog>();
    records->insert({ &LuaV2::MorrowindRecords::Cell, "Upper", "Upper Landing" });
    scripts->mRecords = records;
    scripts->mSources.push_back({ LuaV2::ScriptKind::Server, "physics.v2.lua", R"(
        local physics = assert(Numidium.Services.PhysicsService)
        local cells = Numidium.Services.WorldService
        local upper = assert(cells:GetCell("Upper").Physics)
        local from = Numidium.Vector3.new(-50, 0, 300)
        local to = Numidium.Vector3.new(-50, 0, 0)
        assert(math.abs(upper:Raycast(from, to).Position.Z - 200) < 0.01)
        assert(math.abs(cells:GetCell("Physics").Physics:Raycast(from, to).Position.Z - 32) < 0.01)
        local top = Numidium.Vector3.new(64, 0, 132)
        local bottom = Numidium.Vector3.new(64, 0, -68)
        local Ray = Numidium.Ray
        local ray = assert(physics:Raycast(Ray.new(top, bottom - top)))
        assert(math.abs(ray.Distance - 100) < 0.01 and ray.Object == nil)
        assert(not physics:Raycast(Ray.new(top, bottom - top, 50)))
        assert(not pcall(function() physics:Raycast(Ray.new(top, bottom), { Visual = 42 }) end))
        local doorRay = Ray.new(Numidium.Vector3.new(-10, 0, 92), Numidium.Vector3.new(20, 0, 0))
        local doorHit = assert(physics:Raycast(doorRay, { Visual = true }))
        assert(doorHit.Object and doorHit.Object == cells:GetObjectById("3"))
        assert(math.abs(doorHit.Distance - 9) < 0.01)
        assert(table.isfrozen(ray) and typeof(ray.Position) == 'Vector3' and typeof(ray.Normal) == 'Vector3')
        assert(not pcall(function() physics:Raycast({ X = 0, Y = 0, Z = 1 }, bottom) end))
        assert(math.abs(ray.Fraction - 0.5) < 0.001 and ray.Normal.Z > 0.99)
        assert(math.abs(physics:Spherecast(top, bottom, 10).Fraction - 0.45) < 0.001)
        assert(math.abs(physics:Capsulecast(top, bottom, 10, 80).Fraction - 0.3) < 0.001)
        assert(physics:Raycast(top, top) == nil)
        assert(not physics:OverlapsCapsule(top, 16, 120))
        assert(physics:OverlapsCapsule(Numidium.Vector3.new(64, 0, 80), 16, 120))
        assert(physics:OverlapsCapsule(Numidium.Vector3.new(110, 0, 100), 16, 120))
        assert(not pcall(function() physics:Capsulecast(top, bottom, 10, 12) end))
        assert(not pcall(function() physics:Spherecast(top, bottom, -1) end))
        assert(not pcall(function() physics:Raycast(Numidium.Vector3.new(0/0, 0, 0), bottom) end))
    )",
        "test" });

    WorldSession world({}, DoorState{ 3 }, {}, scripts, {}, interior);
    const auto baseline = verifyPrediction(world, 20, 0, 0.231f);
    for (int fps : { 15, 30, 60, 144, 240 })
    {
        for (unsigned delay : { 0u, 3u })
            require((verifyPrediction(world, fps, delay, 0.231f) - baseline).length() < 0.01f,
                "Frame rate or latency changed the final position");
    }
    WorldSession other = world;
    WorldSave save{ "physics-tests", { { "physics.esm" }, "Physics" } };
    save.mConfig.mAdditionalCells.push_back("Upper");
    std::optional<WorldStore> store(std::in_place, save, world);
    world.startObjects();
    restoreInventories(store->data(), world);
    other.startObjects();
    SessionScripts server(world);
    world.prepareSpawn(server.movement());

    verifyRecovery(server.movement());
    verifySwimLevel();
    verifyWaterEntry();
    verifyJumpAndLanding();
    verifyLedgeContacts();
    verifyEnvironmentalDamage(true);
    verifyEnvironmentalDamage(false);
    verifyInputBuffer(server.movement());
    verifyStepSettings(world.graph()->mCast);

    verifyRotatingCollision();
    verifyDoorMotion(world, other);

    const auto account = AccountId::generate();
    const auto* player = world.createCharacter(account, "Walker");
    store->saveRoster(world, account);
    world.addPlayer(*player);
    require(player->mActor.mZ == 33, "Wrong spawn height");
    const auto graph = world.graph();
    const auto dummy = graph->put({ .mId = "idle", .mKind = LuaV2::Kind::NPC, .mParent = "cell:Physics",
        .mPosition = { -100, -180, 85 } });
    for (int tick = 0; tick < physicsHz; ++tick)
        server.step(movementSeconds);
    require(dummy->mState.mGrounded && std::abs(dummy->mState.mPosition.mZ - 33) < 0.1,
        "NPC without a movement package did not fall to the floor");
    const auto approach = [&] {
        return server.movement().simulate({ .mRight = 1, .mRun = true }, movementSeconds,
            { -136, -180, 33 }, {}, "actor:" + std::to_string(player->mActor.mId));
    };
    const auto collision = approach();
    require(collision && collision->mX > 3 && collision->mX <= 4.01, "Player passed through an idle NPC");
    for (const auto flag : { "Disabled", "Dead" })
    {
        graph->setAttribute(dummy, flag, true, true);
        const auto clear = approach();
        require(clear && clear->mX > 10, "Disabled or dead NPC blocked player movement");
        graph->setAttribute(dummy, flag, false, true);
    }
    graph->remove("idle");
    verifyJump(world, server, *player);
    const auto step = server.movement().simulate(decoded->mInput, 0.05, { -120, 0, 33 }, {});
    require(step && step->mX > 15 && std::abs(step->mY) < 0.001, "Forward ignored actor yaw");
    const auto stair = server.movement().simulate({ .mForward = 1, .mRun = true }, 0.05, { -200, 32, 33 }, {});
    require(stair && stair->mY > 31 && std::abs(stair->mZ - 20) < 0.1, "Failed to climb a step");
    const auto slide = server.movement().simulate({ .mForward = 1, .mRight = 1 }, 0.05, { 100, 75, 33 }, {});
    require(slide && slide->mX <= 2.01 && slide->mY > 10, "Wall blocked tangential movement");
    for (unsigned sequence = 2; sequence <= 9; ++sequence)
        world.stepPlayer(player->mActor.mId, MovementIntent{ sequence, { 0, 1, true } }, server.movement(), 0.05);
    require(player->mActor.mX > 95 && player->mActor.mX < 103, "Capsule passed through wall or never moved");

    world.prepareSpawn(server.movement());
    const auto* visitor = world.createCharacter(AccountId::generate(), "Visitor");
    world.addPlayer(*visitor);
    store->saveRoster(world, visitor->mAccount);
    require(visitor->mActor.mX != player->mActor.mX || visitor->mActor.mY != player->mActor.mY,
        "Second player spawned inside the first");
    const auto feet = world.graph()->find("actor:" + std::to_string(player->mActor.mId))->mState.mPosition;
    const auto blocked = server.movement().simulate({ .mRight = 1, .mRun = true }, movementSeconds,
        { feet.mX - 36, feet.mY, feet.mZ }, {}, "actor:" + std::to_string(visitor->mActor.mId));
    require(blocked && blocked->mX > 3 && blocked->mX <= 4.01, "Actor sweep ignored another player");
    const auto actorId = player->mActor.mId;
    const auto actor = world.graph()->find("actor:" + std::to_string(actorId));
    const auto events = graph->observe();
    require(world.activate(actorId, { 9, 0, 1 }, server.activation()) == LuaV2::ActivationDecision::Standard
            && graph->find("9")->mState.mOpen && graph->find("3")->mState.mRevision == 3,
        "A second door did not open independently");
    bool notified = false;
    const auto originalTravel = graph->mTravel;
    graph->mTravel = [&](const auto& source, const auto& destination) {
        require(notified, "Destination loading started before the travel cue");
        return originalTravel(source, destination);
    };
    require(world.activate(actorId, { 7, 0, 1 }, server.activation(), [&] { notified = true; })
            == LuaV2::ActivationDecision::Standard,
        "Could not cross interior portal");
    graph->mTravel = originalTravel;
    require(actor->mState.mParent == "cell:Upper" && player->mActor.mZ == 201
            && world.graph()->find("actor:" + std::to_string(visitor->mActor.mId))->mState.mParent == "cell:Physics",
        "Travel did not isolate occupants");
    require(world.activate(actorId, { 7, 0, 2 }, server.activation()) == LuaV2::ActivationDecision::Reject,
        "Activated portal from wrong cell");
    verifyJump(world, server, *player);
    verifyJump(world, server, *visitor);
    const auto visitorId = visitor->mActor.mId;
    const auto customer = world.graph()->find("player:" + std::to_string(visitorId));
    const auto traveler = world.graph()->find(customer->mState.mActor);
    const auto choose = [&](std::uint8_t option) {
        const auto& page = customer->mState.mInteraction;
        require(page && page->mOptions.size() >= option, "Missing travel option");
        world.updateInteraction(visitorId, LuaV2::InteractionChoice{ page->mRevision, option });
    };
    require(world.activate(visitorId, { 8, 0, 1 }, server.activation()) == LuaV2::ActivationDecision::Standard,
        "Guide did not offer travel");
    require(events->mActivations.size() == 3 && events->mActivations[0].mAction == "Open"
            && events->mActivations[1].mAction == "Travel" && events->mActivations[2].mAction == "Interact"
            && events->mActivations[2].mKind == LuaV2::Kind::NPC,
        "Expected distinct door, portal and NPC activations");
    choose(1);
    require(customer->mState.mInteraction->mOptions.size() == 2, "Offered unloaded destination");
    const auto& travelPage = customer->mState.mInteraction;
    require(travelPage->mOptions[1] == "Upper Landing" && travelPage->mData.at("Price2") == LuaV2::Value(10.)
            && travelPage->mData.at("Gold") == LuaV2::Value(0.),
        "Travel lost the destination name, guild fare or player gold");
    choose(2);
    require(traveler->mState.mParent == "cell:Physics" && travelPage && travelPage->mOptions[1] == "Upper Landing",
        "Unpaid trip left the origin or closed the travel window");
    choose(1);
    require(travelPage && travelPage->mData.contains("Dialogue"), "Cancelling travel did not restore dialogue");
    require(world.inventory().execute(
                traveler->mState.mId, { LuaV2::InventoryAction::Create, "record:gold_001", {}, {}, 10 }, true),
        "Create fare");
    choose(1);
    require(travelPage && travelPage->mData.at("Gold") == LuaV2::Value(10.), "Travel did not refresh available gold");
    choose(2);
    require(traveler->mState.mParent == "cell:Upper" && !customer->mState.mInteraction
            && std::get<double>(world.graph()->find("inventory:8")->mPrivate.at("GoldPool")) == 10,
        "Paid travel failed to move, close or charge");
    // The portal user disconnects before the tick commits. The paying traveler stays.
    const auto character = player->mCharacter;
    const auto expected = player->mActor;
    const auto payingCharacter = visitor->mCharacter;
    world.inventory().leave(actor->mState.mId);
    world.removePlayer(expected.mId);
    world.graph()->removePlayer("player:" + std::to_string(expected.mId));
    require(world.changedPositions().size() == 2, "Missing pending character positions");
    store->saveChanges(world);
    store.reset();
    world.removePlayer(visitorId);
    save.mConfig.mWorldId = world.identity().mId;
    {
        WorldStore restored(save, other);
        other.startObjects();
        const auto restoredCell = other.graph()->find("cell:Physics");
        restoredCell->mState.mAttributes["HumanoidHeight"] = 133.0;
        restoreInventories(restored.data(), other);
        require(restoredCell->mState.mAttributes.at("HumanoidHeight") == LuaV2::Value(133.0),
            "A legacy cell snapshot replaced the loaded skeleton height");
        require(other.graph()->find("9")->mState.mOpen && other.graph()->find("9")->mState.mRevision == 1
                && other.graph()->mOutgoingActivations.empty(),
            "Reloading a second door lost its state or replayed its sound");
        require(other.identity().mPositions.at(payingCharacter).mCell == "cell:Upper"
                && std::get<double>(other.graph()->find("inventory:8")->mPrivate.at("GoldPool")) == 10,
            "Travel fare lost after disconnect");
        const auto& position = other.identity().mPositions.at(character);
        require(position.mCell == "cell:Upper" && position.mZ == expected.mZ && position.mX == expected.mX,
            "Saved position lost height");
    }

    // Format 3 stored offsets from a prototype door. Preserve the roster, then find a new floor.
    const auto db = save.mUserData / "multiplayer" / "worlds" / world.identity().mId.toString() / "world.sqlite3";
    Sqlite3::makeDb(db.string(),
        "ALTER TABLE characters DROP COLUMN z; ALTER TABLE characters DROP COLUMN placed;"
        "UPDATE world SET version = 3;");
    {
        WorldStore migrated(save, other);
        require(other.characters(account).front().mId == character && !other.identity().mPositions.contains(character),
            "Migration confused prototype offsets with a physical position");
    }
    WorldStore reopened(save, other);
    other.startObjects();
    SessionScripts resumed(other);
    other.prepareSpawn(resumed.movement());
    const auto* returning = other.selectCharacter(account, character);
    require(returning && returning->mActor.mZ == 33, "Missing spawn after migration");
}

void verifyStreaming(Network::Content::Config config)
{
    using namespace Network;
    config.mCell = "Esm3ExteriorCell:-1:0";
    config.mAdditionalCells.clear();
    const std::string east = "cell:Esm3ExteriorCell:0:0";
    const std::string ocean = "cell:Esm3ExteriorCell:5:0";
    const auto portal = std::to_string(0x0100000b);
    const auto account = AccountId::generate();
    WorldSave save{ "streaming-tests", config };
    auto world = Content::loadWorld(config);
    const auto& cells = world.worldContent();
    require(cells && cells->mPathgrid && cells->mPathgrid->mPoints.at(1).x() == -8192 + 100,
        "Exterior pathgrid was not translated to world coordinates");
    const auto origin = cells->readCell("Esm3ExteriorCell:0:0");
    const auto interior = cells->readCell("Network Test Interior");
    require(origin.mPathgrid && origin.mPathgrid->mPoints.at(1).x() == 300 && interior.mPathgrid
            && interior.mPathgrid->mPoints.at(1).x() == 200,
        "Interior pathgrid override collided with the exterior origin");
    require(!cells->readCell("Esm3ExteriorCell:5:0").mPathgrid, "Deleted pathgrid survived plugin override");
    std::optional<WorldStore> store(std::in_place, save, world);
    world.startObjects();
    restoreInventories(store->data(), world);
    SessionScripts server(world);
    world.prepareSpawn(server.movement());
    const auto graph = world.graph();
    require(!graph->find(east) && !graph->find(ocean), "Loaded unrelated cells at startup");
    const auto* first = world.createCharacter(account, "Walker");
    const auto character = first->mCharacter;
    store->saveRoster(world, account);
    world.addPlayer(*first);
    const auto actor = graph->find("actor:" + std::to_string(first->mActor.mId));
    const auto secondAccount = AccountId::generate();
    const auto* second = world.createCharacter(secondAccount, "Observer");
    store->saveRoster(world, secondAccount);
    world.addPlayer(*second);
    server.step(movementSeconds);
    require(graph->mActiveCells.size() == 9 && graph->find(portal), "Shared radius or mod-added portal missing");
    require(!graph->mPinCell("Unknown interior", true), "Missing interior was accepted");
    constexpr float turn = 2 * std::numbers::pi_v<float>;
    require(graph->mTravel(actor, { config.mCell, { -45, 4096, -2000 }, -turn + 0.5f }),
        "Could not approach streamed border");
    require(std::abs(actor->mState.mRotation.mZ - 0.5f) < 0.00001f, "Travel lost the destination heading");
    const auto west = actor->mState.mParent;
    require(world.replicationRegion(west).contains(east) && !world.replicationRegion(west).contains(ocean)
            && world.replicationRegion("cell:Physics").size() == 1,
        "Actor visibility leaked or cut off at an exterior seam");
    const auto z = actor->mState.mPosition.mZ;
    graph->put({ .mId = "across", .mKind = LuaV2::Kind::Creature, .mParent = east,
        .mPosition = { 4, 4096, z }, .mBounds = { 24, 100 } });
    const auto contact = server.movement().simulate(
        { .mRight = 1, .mRun = true }, movementSeconds, { -40, 4096, z }, {}, actor->mState.mId);
    require(contact && contact->mX > 3 && contact->mX <= 4.01, "Creature in neighboring exterior did not block player");
    graph->remove("across");
    for (int i = 0; i < 30 && actor->mState.mParent != east; ++i)
    {
        world.stepPlayer(first->mActor.mId, MovementIntent{ first->mActor.mMovementSequence + 1, { .mRight = 1 } },
            server.movement(), movementSeconds);
        server.step(movementSeconds);
    }
    require(actor->mState.mParent == east && graph->mActiveCells.size() == 12, "Failed to walk into a plugin cell");
    require(world.replicationRegion(east).contains(west), "Lost adjacent actors after the crossing");
    require(world.activate(first->mActor.mId, { 0x0100000b, 0, 1 }, server.activation())
            == LuaV2::ActivationDecision::Standard,
        "Streamed portal was rejected");
    server.step(movementSeconds);
    require(actor->mState.mParent == ocean && graph->mActiveCells.size() == 18, "Players lost independent active areas");
    graph->setAttribute(graph->find(east), "Visited", true, true);
    graph->setAttribute(graph->find(portal), "Disabled", true, true);
    require(graph->mPinCell("Esm3ExteriorCell:0:0", true), "Could not keep a region active");
    const auto observer = second->mActor.mId;
    world.inventory().leave("actor:" + std::to_string(observer));
    world.removePlayer(observer);
    graph->removePlayer("player:" + std::to_string(observer));
    server.step(movementSeconds);
    require(graph->mActiveCells.contains(east), "Unoccupied pinned cell stopped");
    require(graph->mPinCell("Esm3ExteriorCell:0:0", false), "Unpin failed");
    server.step(movementSeconds);
    require(!graph->mActiveCells.contains(east) && !graph->find(portal), "Vacated portal remained live");
    graph->mSimulationDirty = true;
    store->saveChanges(world);
    store.reset();

    save.mConfig.mWorldId = world.identity().mId;
    auto resumed = Content::loadWorld(config);
    WorldStore reopened(save, resumed);
    resumed.startObjects();
    restoreInventories(reopened.data(), resumed);
    SessionScripts restarted(resumed);
    resumed.prepareSpawn(restarted.movement());
    const auto* returning = resumed.selectCharacter(account, character);
    require(returning != nullptr, "Lost streamed character");
    resumed.addPlayer(*returning, false);
    restarted.step(movementSeconds);
    require(resumed.graph()->mActiveCells.contains(ocean), "Saved player returned to spawn instead of streamed cell");
    require(resumed.graph()->mPinCell("Esm3ExteriorCell:0:0", true) && resumed.graph()->find(portal)
            && resumed.graph()->find(portal)->mState.mAttributes.at("Disabled") == LuaV2::Value(true)
            && resumed.graph()->find(east)->mState.mAttributes.contains("Visited"),
        "Reload failed to restore streamed state");
}

void verifyInterior(const Network::Content::Config& config)
{
    auto world = Network::Content::loadWorld(config);
    require(!world.worldContent()->mGeometry.empty(), "No NIF geometry in the selected interior");
    const auto& catalog = world.worldContent()->mInventory;
    require(catalog.mContents.contains("record:player") && catalog.mRecords.contains("record:gold_001"),
        "Missing TES3 inventory records");
    std::cout << catalog.mPlaced.size() << " placed items and inventory holders" << std::endl;
    const auto baseline = verifyPrediction(world, 30, 0, 0);
    const auto delayed = verifyPrediction(world, 144, 3, 0);
    require((baseline - delayed).length() < 0.01f, "Delayed replay changed the NIF landing position");
    world.startObjects();
    SessionScripts server(world);
    world.prepareSpawn(server.movement());
    const auto* player = world.createCharacter(AccountId::generate(), "Walker");
    world.addPlayer(*player);
    const auto& actor = player->mActor;
    for (int i = 0; i < 30; ++i)
        server.step(0.05);
    require(world.graph()->find("simulation")->mState.mAttributes.contains("Seconds"),
        "World simulation stopped on real content");
    std::cout << world.worldContent()->mGeometry.size() << " bodies, spawn " << actor.mX << ", " << actor.mY << ", "
              << actor.mZ << std::endl;
    verifyJump(world, server, *player);
    const std::string id = "actor:" + std::to_string(actor.mId);
    const auto node = world.graph()->find(id);
    const Physics::Point feet{ static_cast<float>(actor.mX), static_cast<float>(actor.mY),
        static_cast<float>(actor.mZ) };
    const LuaV2::Movement forward{ .mForward = 1, .mPitch = -0.5f };
    const auto move = [&] { return server.movement().simulate(forward, 0.01, feet, {}, id); };
    world.graph()->setAttribute(node, "Encumbrance", 1.2, false);
    const auto heavy = move();
    require(heavy && heavy->mX == 0 && heavy->mY == 0, "Overloaded actor moved");
    world.graph()->setAttribute(node, "Encumbrance", 0.0, false);
    // This disposable session uses the installed TES3 settings and the normal Luau movement service.
    const auto cell = world.graph()->find(node->mState.mParent);
    world.graph()->setAttribute(cell, "Storm", false, true);
    world.graph()->setAttribute(cell, "WindAngle", std::numbers::pi, true);
    world.graph()->setAttribute(cell, "WindOriginX", std::nullopt, true);
    world.graph()->setAttribute(cell, "WindOriginY", std::nullopt, true);
    world.graph()->setAttribute(node, "Speed", 40.0, false);
    const auto distance = [&](const LuaV2::Movement& input) {
        const auto delta = server.movement().simulate(input, movementSeconds, feet, {}, id);
        require(delta.has_value(), "No movement result for an installed-content input");
        return std::hypot(delta->mX, delta->mY);
    };
    const double walk = distance(forward);
    const double run = distance({ .mForward = 1, .mRun = true });
    const double sneak = distance({ .mForward = 1, .mSneak = true });
    require(run > walk && walk > sneak && sneak > 0, "Invalid running, walking or sneaking speed");
    world.graph()->setAttribute(cell, "Storm", true, true);
    const double headwind = distance(forward);
    world.graph()->setAttribute(cell, "Storm", false, true);
    world.graph()->setAttribute(node, "Speed", 60.0, false);
    const double faster = distance(forward);
    std::cout << "Distance per tick, walk/run/sneak/headwind/Speed 60: " << walk << '/' << run << '/' << sneak
              << '/' << headwind << '/' << faster << std::endl;
    require(faster > walk, "Speed attribute did not affect movement");
    world.graph()->setAttribute(node, "Levitate", 40.0, false);
    const auto flying = move();
    require(flying && flying->mZ > 0, "Levitation ignored pitch");
    world.graph()->setAttribute(node, "Levitate", 0.0, false);
    world.graph()->setAttribute(cell, "WaterLevel", feet.mZ + 100.0, true);
    const auto partial = move();
    const auto level = LuaV2::swimLevel(*world.graph(), node->mState, 120);
    require(partial && level && (partial->mZ > 0) == (feet.mZ < *level), "Incorrect partial immersion");
    world.graph()->setAttribute(cell, "WaterLevel", feet.mZ + 200.0, true);
    const auto swimming = move();
    require(swimming && swimming->mZ > 0, "Swimming ignored pitch");
    std::cout << "Jump and landing against NIF geometry passed." << std::endl;
    require(headwind > 0 && headwind < walk, "A headwind did not slow the player");
}

// Integration exercise for a Seyda Neen start with the original Morrowind content.
void verifyDialogue(const Network::Content::Config& config)
{
    auto world = Network::Content::loadWorld(config);
    world.startObjects();
    SessionScripts server(world, SessionMode::Private);
    world.prepareSpawn(server.movement());
    const auto* character = world.createCharacter(AccountId::generate(), "Visitor");
    world.addPlayer(*character);
    const auto id = character->mActor.mId;
    const auto player = world.graph()->find("player:" + std::to_string(id));
    const auto actor = world.graph()->find(player->mState.mActor);
    const auto& placed = world.worldContent()->mInventory.mPlaced;
    const auto npc = std::ranges::find(placed, "record:fargoth", &LuaV2::ObjectState::mRecord);
    require(npc != placed.end(), "Fargoth is missing");
    require(world.graph()->mTravel(actor, { config.mCell, npc->mPosition }), "Unable to approach Fargoth");
    // These are the topics taught by Sellus Gravius during character creation.
    for (const auto topic : { "someone in particular", "specific place", "services", "my trade", "little secret",
             "latest rumors", "little advice" })
        actor->mMechanics["MWTopics"][topic] = true;
    const auto& page = player->mState.mInteraction;
    const auto choose = [&](std::uint8_t index) {
        require(page.has_value(), "Unexpected end of dialogue");
        world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, index });
    };
    const auto ask = [&] {
        require(page.has_value(), "No greeting");
        for (const auto& option : page->mOptions)
            std::cout << option << " / ";
        std::cout << page->mText << std::endl;
        const auto ring = std::ranges::find(page->mOptions, "ring");
        require(ring != page->mOptions.end(), "Missing ring topic");
        choose(static_cast<std::uint8_t>(ring - page->mOptions.begin() + 1));
        require(page && page->mOptions.size() == 2 && !page->canClose(), "Missing forced choice");
        const auto revision = page->mRevision;
        choose(0);
        require(page && page->mRevision == revision, "Closed a forced choice");
    };
    // An unclothed visitor triggers Greeting 2 before Fargoth's personal Greeting 5.
    world.activate(id, { npc->mNetworkId, 0, 1 }, server.activation());
    require(page && page->mText.starts_with("Cover yourself!"), "Missing unclothed greeting");
    choose(0);
    using Action = LuaV2::InventoryAction;
    require(world.inventory().execute(actor->mState.mId, { Action::Create, "record:common_shirt_01", {}, {}, 1 }, true),
        "Could not supply a shirt");
    bool dressed = false;
    for (const auto& [key, item] : world.graph()->objects())
    {
        const auto& state = item->mState;
        if (state.mParent == "inventory:" + actor->mState.mId && state.mRecord == "record:common_shirt_01")
        {
            dressed = world.inventory().execute(actor->mState.mId, { Action::Equip, key, {}, "Shirt", 1, state.mRevision }, true);
            break;
        }
    }
    require(dressed, "Unable to equip the visitor");
    world.activate(id, { npc->mNetworkId, 0, 2 }, server.activation());
    require(page && std::ranges::find(page->mOptions, "someone in particular") != page->mOptions.end(),
        "Missing location-specific topics in Seyda Neen");
    ask();
    require(page->mData.at("JournalUpdated") == LuaV2::Value(true), "Journal was not added to the transcript");
    choose(1);
    require(page && page->canClose() && page->mText.starts_with("Darn"), "Wrong first answer");
    require(world.inventory().execute(
                actor->mState.mId, { LuaV2::InventoryAction::Create, "record:ring_keley", {}, {}, 1 }, true),
        "Could not supply the ring");
    ask();
    require(page->mData.at("JournalUpdated") == LuaV2::Value(false), "Repeated a journal entry");
    const auto& transactions = world.graph()->mOutgoingTransactions;
    const auto beforeReturn = transactions.size();
    choose(2);
    require(page && page->canClose() && page->mText.starts_with("You found it"), "Wrong second answer");
    unsigned removals = 0;
    for (auto index = beforeReturn; index < transactions.size(); ++index)
    {
        const auto& change = transactions[index];
        if (change.mActor != actor->mState.mId)
            continue;
        require(change.mAction == Action::Destroy && change.mItems.size() == 1
                && change.mItems.front().mRecord == "record:ring_keley" && change.mItems.front().mCount == 1,
            "Unexpected player inventory change during Fargoth's ring handoff");
        ++removals;
    }
    require(removals == 1, "Missing or duplicate ring removal for the dialogue transcript");
    require(actor->mMechanics.at("MWJournal").at("ms_fargothring") == LuaV2::Value(100.),
        "Fargoth did not receive his ring");
    const auto& journal = actor->pages().mPortable;
    const auto& history = std::get<Persistence::Value::Array>(journal.at("Morrowind.Journal/History/0").mData);
    unsigned entries = 0;
    unsigned responses = 0;
    // Base Morrowind may lack the explicit finish flag that Tribunal supplies for stage 100.
    const auto& ringQuest = world.worldContent()->mDialogues.at(ESM::RefId::stringRefId("ms_fargothring"));
    for (const auto& row : history)
    {
        const auto& fields = std::get<Persistence::Value::Map>(row.mData);
        if (fields.contains("Day") && std::get<std::string>(fields.at("Id").mData) == "ms_fargothring")
        {
            ++entries;
            require(fields.contains("DaysPassed") && fields.contains("Month")
                    && !std::get<std::string>(fields.at("Text").mData).empty(),
                "Missing journal date or text");
            const auto info = std::ranges::find_if(ringQuest.mInfo, [&](const auto& record) {
                return record.mId.serializeText() == std::get<std::string>(fields.at("Info").mData);
            });
            require(info != ringQuest.mInfo.end()
                    && std::get<double>(fields.at("Status").mData) == static_cast<double>(info->mQuestStatus),
                "The recorded quest status differs from the source INFO");
        }
        if (fields.contains("Speaker") && std::get<std::string>(fields.at("Speaker").mData) == "Fargoth")
            ++responses;
    }
    require(entries == 2 && responses >= 2, "Missing or repeated Fargoth journal entries or topic responses");
    const auto persuade = [&] {
        require(page && page->mData.contains("Persuasion"), "No persuasion service for Fargoth");
        choose(static_cast<std::uint8_t>(std::get<double>(page->mData.at("Persuasion"))));
        require(page && !page->canClose() && page->mData.at("Persuading") == LuaV2::Value(true),
            "Persuasion modal did not open");
    };
    persuade();
    choose(1);
    require(page && page->canClose() && page->mText.empty(), "Cancel lost the conversation");
    persuade();
    choose(2);
    require(page && page->canClose() && !page->mText.empty() && page->mText != npc->mName
            && std::get<std::string>(page->mData.at("Heading")).starts_with("Admire "),
        "Fargoth did not answer using a persuasion INFO");
    choose(0);
    require(!page, "Goodbye failed");
    std::cout << "Fargoth dialogue passed" << std::endl;

    const std::string shop = "Seyda Neen, Arrille's Tradehouse";
    world.graph()->setAttribute(actor, "Mercantile", 25., false);
    require(world.graph()->mTravel(actor, { shop, { -257, -261, 135 } }), "Could not enter the tradehouse");
    const auto& objects = world.graph()->objects();
    const auto merchant = std::ranges::find_if(objects, [](const auto& entry) {
        return entry.second->mState.mRecord == "record:arrille" && entry.second->mState.mKind == LuaV2::Kind::NPC;
    });
    require(merchant != objects.end(), "Arrille is missing");
    const auto& trader = merchant->second->mState;
    require(world.inventory().execute(actor->mState.mId, { Action::Create, "record:common_pants_01", {}, {}, 1 }, true),
        "Could not supply pants");
    const auto sale = std::ranges::find_if(objects, [&](const auto& entry) {
        const auto& state = entry.second->mState;
        return state.mParent == "inventory:" + actor->mState.mId && state.mRecord == "record:common_pants_01";
    });
    require(sale != objects.end() && world.inventory().execute(actor->mState.mId,
        { Action::Equip, sale->first, {}, "Pants", 1, sale->second->mState.mRevision }, true), "Could not equip pants");
    require(world.inventory().execute(actor->mState.mId, { Action::Create, "record:gold_001", {}, {}, 300 }, true),
        "Could not fund barter");
    require(world.activate(id, { trader.mNetworkId, 0, 4 }, server.activation()) == LuaV2::ActivationDecision::Standard
            && page, "Arrille refused dialogue");
    const auto option = std::ranges::find(page->mOptions, "Barter");
    require(option != page->mOptions.end(), "Missing Barter service");
    choose(static_cast<std::uint8_t>(option - page->mOptions.begin() + 1));
    require(page && !page->mItems.empty() && page->mData.at("MerchantGold") == LuaV2::Value(800.),
        "Missing Arrille stock or merchant gold");
    std::cout << "Arrille offers " << page->mItems.size() << " stacks" << std::endl;
    const auto cuirass = std::ranges::find_if(page->mItems, [&](const auto& entry) {
        return world.graph()->find(entry.first)->mState.mName == "Iron Cuirass";
    });
    require(cuirass != page->mItems.end(), "Missing iron cuirass");
    const auto armor = world.graph()->find(cuirass->first);
    const auto origin = armor->mState.mParent;
    const auto stage = [&](int index, const std::string& input) {
        require(page.has_value(), "Barter closed unexpectedly");
        world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, static_cast<std::uint8_t>(index), input });
    };
    const auto stack = std::ranges::find_if(page->mItems, [&](const auto& entry) {
        return world.graph()->find(entry.first)->mState.mStack->mCount >= 3;
    });
    require(stack != page->mItems.end(), "Missing stacked merchandise");
    const auto stackId = stack->first;
    const auto originalCount = world.graph()->find(stackId)->mState.mStack->mCount;
    stage(2, stackId + " 2");
    require(page && page->mItems.at(stackId).mValue == 2, "Partial purchase was not staged");
    stage(3, stackId + " 1");
    require(page && page->mItems.at(stackId).mValue == 1, "Partial purchase was not reduced");
    choose(1);
    require(page && page->mData.contains("Dialogue") && page->mItems.empty()
            && world.graph()->find(stackId)->mState.mStack->mCount == originalCount,
        "Cancel failed to discard the draft");
    const auto reopen = std::ranges::find(page->mOptions, "Barter");
    require(reopen != page->mOptions.end(), "Missing Barter service after cancel");
    choose(static_cast<std::uint8_t>(reopen - page->mOptions.begin() + 1));
    stage(2, armor->mState.mId + " 1");
    require(page && page->mItems.at(armor->mState.mId).mValue == 1 && armor->mState.mParent == origin,
        "Purchase preview moved stock");
    stage(4, "1");
    require(page && page->mText == "Your offer is refused." && armor->mState.mParent == origin,
        "Invalid counteroffer transferred goods");
    const auto pants = world.graph()->equipped(actor->mState.mId, "Pants");
    require(pants && pants->mState.mStack, "Missing equipped pants");
    stage(3, pants->mState.mId + " 1");
    require(page && page->mItems.at(pants->mState.mId).mValue == -1 && pants->mState.mStack->mSlot == "Pants",
        "Sale preview changed equipment");
    const int balance = static_cast<int>(std::get<double>(page->mData.at("Balance")));
    require(balance < 0, "Iron cuirass should cost more than pants");
    // Make a small improvement over the quote deterministic regardless of the roll.
    world.graph()->mGameSettings["fbargainofferbase"] = 1000.;
    const int offer = balance + 1;
    stage(4, std::to_string(offer));
    require(page && page->mData.at("Traded") == LuaV2::Value(true)
            && armor->mState.mParent == "inventory:" + actor->mState.mId
            && pants->mState.mParent == "inventory:" + trader.mId && pants->mState.mStack->mSlot.empty(),
        "Mixed offer did not settle both sides");
    require(actor->mMechanics.contains("Progress") && actor->mMechanics.at("Progress").contains("Mercantile")
            && std::get<double>(actor->mMechanics.at("Progress").at("Mercantile")) > 0.,
        "Successful negotiation did not award Mercantile experience");
    std::cout << "Arrille mixed barter passed at " << -offer << " gold" << std::endl;

    const auto openSpells = [&] {
        require(page && page->mData.contains("Dialogue"), "Spell shop did not return to dialogue");
        const auto service = std::ranges::find(page->mOptions, "Spells");
        require(service != page->mOptions.end(), "Missing Spells service");
        choose(static_cast<std::uint8_t>(service - page->mOptions.begin() + 1));
        require(page && page->mData.at("ServiceList") == LuaV2::Value(std::string("Spells")), "Missing spell shop");
    };
    openSpells();
    const auto bag = world.graph()->find("inventory:" + actor->mState.mId);
    const auto vendor = world.graph()->find("inventory:" + trader.mId);
    const auto sellerGold = [&] { return std::get<double>(vendor->mPrivate.at("GoldPool")); };
    const auto customerGold = [&] { return std::get<double>(page->mData.at("Gold")); };
    const double before = customerGold();
    const double pool = sellerGold();
    std::uint8_t expensive = 0;
    std::uint8_t affordable = 0;
    double price = 0;
    for (std::size_t i = 1; i < page->mOptions.size(); ++i)
    {
        const auto cost = std::get<double>(page->mData.at("Price" + std::to_string(i + 1)));
        std::cout << page->mOptions[i] << " " << cost << "gp" << std::endl;
        if (cost > before)
            expensive = static_cast<std::uint8_t>(i + 1);
        else
        {
            affordable = static_cast<std::uint8_t>(i + 1);
            price = cost;
        }
    }
    require(expensive && affordable && price > 0, "Expected both affordable and expensive spells");
    const auto denied = page->mOptions[expensive - 1];
    choose(expensive);
    require(page && !bag->mPrivate.contains("Spell:" + denied) && customerGold() == before && sellerGold() == pool,
        "Unaffordable spell changed the spellbook or balances");
    const auto learned = page->mOptions[affordable - 1];
    const auto revision = page->mRevision;
    choose(affordable);
    const auto spellbook = world.inventory().spellbook(bag);
    require(page && page->mData.at("Purchased") == LuaV2::Value(true) && customerGold() == before - price
            && sellerGold() == pool + price && std::ranges::find(spellbook, learned) != spellbook.end()
            && std::ranges::find(page->mOptions, learned) == page->mOptions.end(),
        "Spell purchase did not settle and refresh");
    world.updateInteraction(id, LuaV2::InteractionChoice{ revision, affordable });
    require(page && customerGold() == before - price && sellerGold() == pool + price, "Replayed a spell purchase");
    choose(1);
    openSpells();
    require(std::ranges::find(page->mOptions, learned) == page->mOptions.end(), "Offered an already purchased spell");
    choose(1);
    choose(0);
    std::cout << "Arrille spell purchase passed" << std::endl;

    // Exercise the private console against the complete ordered ESM catalog, including large topics.
    auto& graph = *world.graph();
    std::size_t steps = 1;
    for (const auto& [key, dialogue] : world.worldContent()->mDialogues)
        steps += dialogue.mInfo.size() + 1;
    const auto fill = [&] {
        graph.mReplication.mOutgoing.clear();
        graph.deliver({ "Numidium.Command", { 1., std::string("FillJournal"), false }, player->mState.mId });
        server.stepPaused(0.05);
        const auto& events = graph.mReplication.mOutgoing;
        const auto reply = std::ranges::find(events, "Numidium.Command", &LuaV2::RemoteMessage::mName);
        require(reply != events.end() && std::get<bool>(reply->mArguments.at(1)), "FillJournal was not accepted");
        for (std::size_t i = 0; i < steps; i += 64)
            graph.mSimulate(0.);
        return std::get<double>(journal.at("Morrowind.Journal/Count").mData);
    };
    const auto count = fill();
    require(count > 1000 && actor->mMechanics.at("MWTopics").size() > 100
            && actor->mMechanics.at("MWJournal").size() > 100, "FillJournal did not populate the catalog");
    require(fill() == count, "FillJournal duplicated recorded responses or entries");
    std::cout << "Filled the journal with " << count << " rows" << std::endl;
}

void verifyTravel(const Network::Content::Config& config)
{
    require(!config.mAdditionalCells.empty(), "Configure an origin and a transport destination");
    auto origin = config;
    origin.mAdditionalCells.clear();
    auto world = Network::Content::loadWorld(origin);
    world.startObjects();
    SessionScripts server(world);
    world.prepareSpawn(server.movement());
    require(!world.graph()->find("cell:" + config.mAdditionalCells.front()), "Destination was preloaded");

    const auto* player = world.createCharacter(AccountId::generate(), "Traveler");
    world.addPlayer(*player);
    const auto id = player->mActor.mId;
    const auto customer = world.graph()->find("player:" + std::to_string(id));
    const auto actor = world.graph()->find(customer->mState.mActor);
    const auto& catalog = world.worldContent()->mInventory;
    const auto& destination = config.mAdditionalCells.front();
    const auto guide = std::ranges::find_if(catalog.mPlaced, [&](const auto& npc) {
        const auto merchant = catalog.mActors.find(npc.mRecord);
        return npc.mParent == actor->mState.mParent && merchant != catalog.mActors.end()
            && std::ranges::find(merchant->second.mTravel, destination, &LuaV2::Destination::mCell)
            != merchant->second.mTravel.end();
    });
    require(guide != catalog.mPlaced.end(), "No guide serves this route");

    // Place the test player near the guide. The destination and fare come from the normal dialogue path.
    require(world.graph()->mTravel(actor, { config.mCell, guide->mPosition }), "Could not approach the guide");
    require(world.inventory().execute(
                actor->mState.mId, { LuaV2::InventoryAction::Create, "record:gold_001", {}, {}, 1000 }, true),
        "Could not fund travel");
    require(world.activate(id, { guide->mNetworkId, 0, 1 }, server.activation()) == LuaV2::ActivationDecision::Standard,
        "Guide refused dialogue");

    const auto choose = [&](std::string_view caption) {
        const auto& page = customer->mState.mInteraction;
        require(page.has_value(), "Travel dialogue closed early");
        const auto& options = page->mOptions;
        const auto option = std::ranges::find_if(options, [&](const auto& text) { return text.starts_with(caption); });
        require(option != options.end(), "Missing travel choice");
        const auto index = static_cast<std::uint8_t>(option - options.begin() + 1);
        world.updateInteraction(id, LuaV2::InteractionChoice{ page->mRevision, index });
    };
    choose("Travel");
    const auto* record = world.graph()->mRecords->find(destination, "Cells");
    const auto& name = record && !record->mName.empty() ? record->mName : destination;
    const auto& page = customer->mState.mInteraction;
    require(page && page->mData.at("ServiceList") == LuaV2::Value(std::string("Travel"))
            && page->mOptions.front() == "Cancel", "Missing travel window");
    for (std::size_t i = 1; i < page->mOptions.size(); ++i)
        std::cout << page->mOptions[i] << " " << std::get<double>(page->mData.at("Price" + std::to_string(i + 1)))
                  << "gp" << std::endl;
    const auto resident = world.graph()->find(guide->mId);
    world.graph()->setAttribute(resident, "TravelTest", true, true);
    choose(name);
    require(!customer->mState.mInteraction && actor->mState.mParent == "cell:" + destination, "Trip failed");
    verifyJump(world, server, *player);
    server.step(movementSeconds);
    server.step(movementSeconds);
    require(!world.graph()->find(guide->mId), "The origin guide remained active");
    require(world.graph()->mTravel(actor, { config.mCell, guide->mPosition }), "Could not revisit the origin");
    const auto restored = world.graph()->find(guide->mId);
    require(restored && restored != resident && restored->mState.mAttributes.contains("TravelTest"),
        "Revisiting a streamed cell reset the guide");
    std::cout << guide->mName << " transported the player to " << name << std::endl;
}
