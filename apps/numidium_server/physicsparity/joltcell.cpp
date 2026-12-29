#include <components/misc/bounds.hpp>
#include <components/misc/convert.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <apps/numidium/mwphysics/clientqueries.hpp>
#include <apps/numidium/mwphysics/occupancy.hpp>
#include <apps/numidium/mwphysics/workerqueries.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/network/content.hpp>
#include <components/physics/backend/jolt/runtime.hpp>
#include <components/physics/backend/jolt/scene.hpp>
#include <components/physics/scene.hpp>
#include <components/resource/collisionshapeinstance.hpp>

#include <cmath>
#include <future>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace
{
    void verifyUpwardEscape()
    {
        using namespace Physics;
        Jolt::Scene world;
        Resource::CollisionShape floor;
        floor.mRoot = Resource::Heightfield{ 2, 2, 128, { 0, 0, 0, 0 }, true };
        world.add(1, floor, {}, Layer::Terrain);
        const auto sweep = [&](float z, Point delta, float tolerance, bool overlap = false) {
            const Point start{ 40, 60, z };
            Query query{ start, { 40 + delta.mX, 60 + delta.mY, z + delta.mZ }, 16, 120, overlap, true };
            query.mUpwardEscape = tolerance;
            return world.cast(query);
        };
        constexpr float feet = 60.f - 0.0005f;
        constexpr float tolerance = 0.004f;
        constexpr Point up{ 0, 0, 34 };
        if (!sweep(feet, up, 0) || sweep(feet, up, tolerance) || !sweep(feet, { 0, 0, -2 }, tolerance)
            || !sweep(feet, {}, tolerance, true) || !sweep(59.9f, up, tolerance))
            throw std::runtime_error("Upward clearance changed landing or overlap handling");
        Resource::CollisionShape ceiling;
        ceiling.mRoot = Box{ { 100, 100, 1 } };
        world.add(2, ceiling, { { 40, 60, 126 } }, Layer::World);
        const auto obstruction = sweep(feet, up, tolerance);
        if (!obstruction || obstruction->mBodyId != 2 || std::abs(obstruction->mFraction * 34 - 5.0005f) > 0.001f)
            throw std::runtime_error("Upward clearance bypassed a low ceiling");
    }

    void verifyCollisionInstances()
    {
        using namespace Physics;
        auto mesh = std::make_shared<TriangleMesh>();
        mesh->mVertices = { { 0, 0, 0 }, { 8, 0, 0 }, { 0, 4, 0 } };
        mesh->mTriangles = { { 0, 1, 2 } };
        auto source = std::make_shared<Resource::CollisionShape>();
        source->mChildren.push_back({ mesh, glm::translate(glm::mat4(1), glm::vec3(1, 0, 0)), { 1, 2, 1 }, 7 });
        source->mChildren.push_back({ mesh, glm::translate(glm::mat4(1), glm::vec3(0, 0, 3)), { 1, 1, 1 }, 8 });
        source->mAvoid.push_back({ mesh, glm::translate(glm::mat4(1), glm::vec3(0, 0, -4)) });
        source->mAnimatedShapes.emplace(7, 0);
        using Instance = Resource::CollisionShapeInstance;
        const auto first = std::make_shared<Instance>(source);
        const auto second = std::make_shared<Instance>(source);
        first->setScale(2);
        const auto nav = Instance::navigation(first);
        const auto pose = glm::translate(glm::dmat4(1.0), glm::dvec3(10, 3, 5));
        const auto initial = nav.mSolid.mBounds(pose);
        if (initial.xMax() != 28 || initial.yMax() != 19 || initial.zMax() != 11
            || nav.mAvoid.mBounds(pose).zMin() != -3 || nav.mAvoid.mIdentity == nav.mSolid.mIdentity
            || nav.mSolid.mParts().at(1).mScale.y() != 4)
            throw std::runtime_error("Incorrect scaled collision placement");
        const auto change = glm::translate(glm::mat4(1), glm::vec3(4, 0, 0));
        if (!first->animate(0, change, { 1, 1, 1 }) || first->animate(0, change, { 1, 1, 1 })
            || nav.mSolid.mBounds(pose).xMax() != 34 || nav.mSolid.mParts().at(1).mTransform[3].x != 8
            || second->bounds(pose).xMax() != 19 || source->mChildren[0].mTransform[3].x != 1)
            throw std::runtime_error("Animated placement changed a shared source or stale navigation view");
        auto world = Jolt::createWorldQueries("overlay");
        const auto handle = world->add(42, *first->mGeometry, { { 10, 3, 5 } }, 2, Layer::World);
        const auto draw = [&] {
            Misc::Boundsd bounds;
            world->debugTriangles([&](Point a, Point b, Point c) {
                for (auto p : { a, b, c })
                    bounds.expandBy(Misc::Vec3d(p.mX, p.mY, p.mZ));
            });
            return bounds;
        };
        if (std::abs(draw().xMax() - 34) > 0.01)
            throw std::runtime_error("Jolt debug geometry lost the compound child pose");
        world->setEnabled(handle, false);
        if (draw().valid())
            throw std::runtime_error("Disabled collision still drawn");
        world->remove(handle);
        if (draw().valid())
            throw std::runtime_error("Removed collision still drawn");
    }

    void verifyWorkerQueries()
    {
        using namespace MWPhysics;
        using namespace Physics;
        using Vec = Misc::Vec3f;
        ClientQueries<int> registry(WorldQueries::create("worker-fixture"));
        int actor = 1, other = 2, wall = 3, floor = 4, projectile = 5, box = 6;
        Resource::CollisionShape shape;
        shape.mRoot = Box{ { 1, 12, 10 } };
        registry.add(wall, CollisionType_World, CollisionType_Actor | CollisionType_Projectile, shape, { { 10, 0, 5 } });
        shape.mRoot = Box{ { 32, 32, 2 } };
        registry.add(floor, CollisionType_World, CollisionType_Actor, shape, { { 0, 0, -2 } });
        registry.sync(actor, CollisionType_Actor, CollisionType_AnyPhysical, { { 0, 0, 5 } }, { 2, 2, 4 }, true);
        const Vec start(0, 0, 5), end(20, 0, 5);
        const auto silent = [](const int&, Vec, Vec) { throw std::runtime_error("Unexpected projectile"); };
        const auto check = [&](const WorkerQueries<int>& step, const int& me, Vec to, const int* target,
                               float fraction, bool ground = false) {
            const auto hit = step.trace(me, start, to, ground, ground, silent);
            if (step.owner(hit.mObject) != target || std::abs(hit.mFraction - fraction) * (to - start).length() > 0.1f
                || (target && (ground ? hit.mPlaneNormal.z() < 0.99f : hit.mPlaneNormal.x() > -0.99f)))
                throw std::runtime_error("Worker sweep expected " + std::to_string(target ? *target : 0)
                    + " at " + std::to_string(fraction) + ", got "
                    + std::to_string(hit.mObject && step.owner(hit.mObject) ? *step.owner(hit.mObject) : 0)
                    + " at " + std::to_string(hit.mFraction));
            return hit.mObject;
        };

        WorkerQueries<int> first(registry, {});
        check(first, actor, end, &wall, 0.35f);
        const auto support = check(first, actor, { 0, 0, -59 }, &floor, 1.f / 64, true);
        if (registry.resolve(support.mIndex) != &floor)
            throw std::runtime_error("Lost standing placement");
        int contacts = 0;
        first.penetration(actor, { 0, 0, 3 }, [&](Vec normal, float depth) {
            if (normal.z() < 0.99f || std::abs(depth - 1) > 0.1f)
                throw std::runtime_error("Incorrect hypothetical penetration");
            ++contacts;
        });
        if (!contacts)
            throw std::runtime_error("Missing penetration");
        check(first, actor, end, &wall, 0.35f);

        registry.sync(other, CollisionType_Actor, CollisionType_AnyPhysical, { { 3, 0, 5 } }, { 2, 2, 4 }, true);
        WorkerQueries<int> pair(registry, {});
        check(pair, actor, end, &other, 0);
        check(pair, actor, { -20, 0, 5 }, nullptr, 1);
        if (pair.owner(pair.trace(actor, start, end, false, true, silent).mObject) != &wall)
            throw std::runtime_error("Actor exclusion clipped wall");
        registry.sync(other, CollisionType_Actor, CollisionType_World, { { 3, 0, 5 } }, { 2, 2, 4 }, true);
        WorkerQueries<int> ignored(registry, {});
        check(ignored, actor, end, &wall, 0.35f);
        registry.remove(other);
        registry.sync(box, CollisionType_Actor, CollisionType_World,
            { { 0, 0, 5 }, { 0, 0, 0.70710678f, 0.70710678f } }, { 1, 3, 4 });
        WorkerQueries<int> rotated(registry, {});
        check(rotated, box, end, &wall, 0.3f);
        registry.remove(box);
        registry.sync(projectile, CollisionType_Projectile, CollisionType_AnyPhysical, { { 4, 0, 5 } }, { 0.5f, 0, 0 });
        WorkerQueries<int> crossing(registry, 0.f);
        int notifications = 0;
        const auto blocker = crossing.trace(actor, start, end, false, false, [&](const int& owner, Vec, Vec) {
            if (&owner != &projectile)
                throw std::runtime_error("Wrong projectile owner");
            ++notifications;
        });
        if (notifications != 1 || crossing.owner(blocker.mObject) != &wall)
            throw std::runtime_error("Projectile blocked actor or missed notification");
        const auto impact = crossing.projectile(projectile, &actor, { -8, 0, 5 }, end);
        const auto actorHit = crossing.projectile(projectile, nullptr, { -8, 0, 5 }, end);
        const auto surface = crossing.projectile(projectile, &actor, { 4, 0, 5 }, { 4, 0, -5 });
        if (!impact || impact->mOwner != &wall || std::abs(impact->mPoint.x() - 9) > 0.1f
            || !actorHit || actorHit->mOwner != &actor || !surface || surface->mGroup != CollisionType_Water
            || crossing.projectile(projectile, &actor, start, start))
            throw std::runtime_error("Worker projectile self, caster, water or wall filter changed");
        // Other jobs share this read-only step until the barrier publishes new poses.
        std::array<std::future<void>, 4> readers;
        for (auto& reader : readers)
            reader = std::async(std::launch::async, [&] {
                for (int i = 0; i < 32; ++i)
                {
                    check(crossing, actor, { 0, 0, 20 }, nullptr, 1);
                    const auto next = crossing.projectile(projectile, &actor, { -8, 0, 5 }, end);
                    if (!next || next->mOwner != &wall)
                        throw std::runtime_error("Lost projectile candidate during concurrent sweeps");
                }
            });
        for (auto& reader : readers)
            reader.get();
        crossing.publish(projectile, { { 15, 0, 5 } });
        check(crossing, actor, end, &wall, 0.35f);
        registry.remove(floor);
        WorkerQueries<int> water(registry, 0.f);
        if (registry.resolve(support.mIndex) || !water.trace(actor, start, { 0, 0, -59 }, true, false, silent).mWater
            || water.trace(actor, start, { 0, 0, 20 }, false, false, silent).mObject)
            throw std::runtime_error("Removed support or water departure failed");
    }

    void verifyClientQueries()
    {
        using namespace MWPhysics;
        using namespace Physics;
        Occupancy proxy{ {}, { 2, 1.9, 4 } };
        if (proxy.intersects({ 3, 0, 0 }, 1) || !proxy.intersects({ 2.99, 0, 0 }, 1))
            throw std::runtime_error("Incorrect initial actor occupancy boundary");
        proxy.update({ 10, 0, 0 }, {}, { 2, 1.9, 4 });
        if (!proxy.intersects({ 13.01, 0, 0 }, 1) || proxy.intersects({ 13.021, 0, 0 }, 1)
            || !proxy.intersects({ 12, 1.9, 4 }, 0.01) || proxy.intersects({ 13, 2.9, 0 }, 1))
            throw std::runtime_error("Actor occupancy lost proxy padding or corner distance");
        proxy.update({ 10, 0, 0 }, Misc::Rotation(0.5, Misc::Vec3d(0, 0, 1)), { 2, 1.9, 4 });
        if (!proxy.intersects({ 13.686, 0, 0 }, 1) || proxy.intersects({ 13.687, 0, 0 }, 1))
            throw std::runtime_error("Incorrect rotated actor occupancy");

        verifyCollisionInstances();
        verifyWorkerQueries();
        ClientQueries<int> client(WorldQueries::create("client-fixture"));
        int player = 1, actor = 2, wall = 3, door = 4, camera = 5, visual = 6, projectile = 7;
        Resource::CollisionShape shape;
        shape.mRoot = Box{ { 1, 8, 8 } };
        const int objects = CollisionType_Actor | CollisionType_HeightMap | CollisionType_Projectile;
        const int actors = CollisionType_World | CollisionType_HeightMap | CollisionType_Actor | CollisionType_Projectile;
        const auto first = client.add(wall, CollisionType_World, objects, shape, { { 24, 0, 0 } });
        client.add(door, CollisionType_Door, objects, shape, { { 16, 0, 0 } });
        client.add(camera, CollisionType_CameraOnly, objects, shape, { { 12, 0, 0 } });
        client.add(visual, CollisionType_VisualOnly, objects, shape, { { 10, 0, 0 } });
        client.sync(player, CollisionType_Actor, actors, { { 4, 0, 0 } }, { 1, 1, 4 }, true);
        client.sync(actor, CollisionType_Actor, actors, { { 8, 0, 0 } }, { 1, 1, 4 });
        client.sync(projectile, CollisionType_Projectile, CollisionType_AnyPhysical, { { 2, 0, 0 } }, { 0.5f, 0, 0 });
        const Query ray{ {}, { 30, 0, 0 } };
        const int* owner = nullptr;
        const auto check = [&](int mask, int group, const int* expected, const ClientQueries<int>::Filter& accept = {}) {
            auto hit = client.cast(ray, mask, group, accept, owner);
            if (hit.has_value() != bool(expected) || owner != expected || (hit && (hit->mBody || hit->mBodyId)))
                throw std::runtime_error("Client placement, mask or identity mismatch");
        };
        const auto ignoreSelf = [&](const int* candidate, int) { return candidate != &player; };
        check(CollisionType_Default, 0xff, &player);
        check(CollisionType_Default, 0xff, &actor, ignoreSelf);
        check(CollisionType_Default & ~CollisionType_Actor, 0xff, &door);
        check(CollisionType_Default, 0xff, &door, [](const int*, int group) { return group != CollisionType_Actor; });
        check(CollisionType_CameraOnly | CollisionType_World, 0xff, &camera);
        check(CollisionType_CameraOnly | CollisionType_VisualOnly, 0xff, &visual);
        check(CollisionType_Projectile, CollisionType_Actor, &projectile);
        check(CollisionType_World, CollisionType_World, nullptr);
        client.sync(actor, CollisionType_Actor, CollisionType_World, { { 8, 0, 0 } }, { 1, 1, 4 });
        check(CollisionType_Actor, CollisionType_Actor, nullptr, ignoreSelf);
        check(CollisionType_Actor, 0xff, &actor, ignoreSelf);
        client.sync(actor, CollisionType_Actor, actors, { { 9, 10, 0 } }, { 2, 2, 4 });
        check(CollisionType_Default, 0xff, &door, ignoreSelf);
        client.move(door, { { 32, 0, 0 } });
        wall = 8;
        check(CollisionType_Default, 0xff, &wall, ignoreSelf);
        client.replace(wall, shape, { { 18, 0, 0 } }, 2);
        const auto hit = client.cast({ {}, { 30, 0, 0 }, 1 }, CollisionType_World, 0xff, {}, owner);
        if (owner != &wall || !hit || std::abs(hit->mFraction * 30 - 15) > 0.1f)
            throw std::runtime_error("Scaled client placement did not move");
        client.remove(wall);
        check(CollisionType_World, 0xff, nullptr);
        if (client.add(wall, CollisionType_World, objects, shape, { { 18, 0, 0 } }) == first)
            throw std::runtime_error("Recycled a client placement ID");

        // With the actor at +X the convex callback uses the actor's -X face.
        // A mesh door instead reports its own +X face. Door rotation depends on the sign.
        const auto checkDoor = [&](bool mesh, bool expected) {
            int count = 0;
            client.contacts(door, CollisionType_Actor, CollisionType_Door,
                [&](const int& other, Point point, Point normal) {
                    if (&other != &actor || std::abs(point.mX - (mesh ? 41.f : 40.5f)) > 0.1f
                        || (mesh ? normal.mX < 0.99f : normal.mX > -0.99f))
                        throw std::runtime_error("Incorrect door contact orientation");
                    ++count;
                });
            if ((count != 0) != expected)
                throw std::runtime_error("Incorrect door blocker");
        };
        client.move(door, { { 40, 0, 0 } });
        client.sync(actor, CollisionType_Actor, actors | CollisionType_Door, { { 42.5f, 0, 0 } }, { 2, 2, 4 }, true);
        checkDoor(false, true);
        auto face = std::make_shared<TriangleMesh>();
        face->mVertices = { { 1, -4, -5 }, { 1, 4, -5 }, { 1, -4, 5 }, { 1, 4, 5 } };
        face->mTriangles = { { 0, 1, 2 }, { 2, 1, 3 } };
        Resource::CollisionShape detail;
        detail.mChildren.push_back({ face });
        client.replace(door, detail, { { 40, 0, 0 } }, 1);
        checkDoor(true, true);
        client.sync(actor, CollisionType_Actor, CollisionType_World, { { 42.5f, 0, 0 } }, { 2, 2, 4 }, true);
        checkDoor(true, false);
        client.remove(actor);
        checkDoor(true, false);
        if (client.world().cast({ {}, { 15, 0, 0 } }, nullptr, Layer::World | Layer::Terrain | Layer::Door)
            || !client.world().cast(ray, nullptr, Layer::World))
            throw std::runtime_error("Line of sight included an actor or excluded a blocker");

        const auto water = [&](float start, float end, float radius, float expected) {
            const auto result = client.cast({ { 0, 0, start }, { 2, 0, end }, radius }, CollisionType_Water,
                CollisionType_Actor, {}, owner, 0.f);
            if (owner || (expected < 0 ? result.has_value()
                                       : !result || std::abs(result->mFraction - expected) > 1e-6f))
                throw std::runtime_error("Incorrect client water crossing");
        };
        water(10, -15, 0, 0.4f);
        water(-10, 15, 0, 0.4f);
        water(0, 15, 0, -1);
        water(10, -15, 2, 0.32f);
        water(-10, 15, 2, -1);
        water(-1, -15, 2, 0);
        water(2, 15, 2, -1);
        water(1, 1, 2, -1);
    }
}

void verifyJoltRuntime()
{
    using namespace Physics;
    verifyClientQueries();
    verifyUpwardEscape();
    const Occupant actor{ { 20, 0, 0 }, { 4, 20 } };
    const Query rayToActor{ { 0, 0, 10 }, { 40, 0, 10 } };
    for (float radius : { 0.f, 2.f })
    {
        auto probe = rayToActor;
        probe.mRadius = radius;
        for (float height : { 0.f, radius * 4 })
        {
            probe.mHeight = height;
            const auto hit = castActor(probe, actor);
            if (!hit || std::abs(hit->mFraction * 40 - (16 - radius)) > 0.1f || hit->mNormal.mX > -0.99f)
                throw std::runtime_error("Incorrect actor sweep");
        }
    }
    if (castActor({ { 20, 0, 10 }, { 20, 0, 10 } }, actor).value().mFraction != 0
        || castActor({ { 0, 0, 24 }, { 40, 0, 24 }, 2 }, actor))
        throw std::runtime_error("Incorrect initial actor overlap or cap clearance");
    auto shape = std::make_shared<Resource::CollisionShape>();
    shape->mRoot = Box{ { 32, 32, 2 } };
    Scene world({ { 1, shape, { { 0, 0, 20 } } }, { 2, shape, {}, 1, Layer::Terrain },
        { 3, shape, { { 0, 0, 40 } }, 1, Layer::Door } });
    Query ray{ { 0, 0, 50 }, { 0, 0, -10 } };
    const auto check = [&](std::uint32_t id) {
        const auto hit = world.cast(ray).value();
        if (hit.mBodyId != id || hit.mBody != world.handle(id))
            throw std::runtime_error("Wrong placement or leaked backend handle");
    };
    check(3);
    const auto door = world.handle(3);
    const Point probe{ 0, 0, 42.5f };
    const auto contacts = world.getContacts(probe, Sphere{ 1 });
    if (contacts.empty() || contacts.front().mBody != door || contacts.front().mNormal.mZ < 0.99f
        || std::abs(contacts.front().mDepth - 0.5f) > 0.0001f || !world.contactTest(probe, Sphere{ 1 }, door)
        || world.getBounds(door).value().mMax.mZ != 42)
        throw std::runtime_error("Jolt contact or bounds mismatch");
    if (world.shapeCast(ray.mFrom, ray.mTo, Box{ { 1, 1, 1 } }).value().mBody != door
        || world.findSupport(ray.mFrom, Cylinder{ 1, 4 }, 16).value().mBody != door)
        throw std::runtime_error("Jolt hull missed the door");
    const Occupant occupant{ { 0, 0, 35 }, { 1, 10 } };
    if (!world.overlaps(3, { { 0, 0, 40 } }, occupant) || world.overlaps(3, { { 60, 0, 40 } }, occupant)
        || world.canReachBody(ray.mFrom, 3, 9) != true || world.canReachBody(ray.mFrom, 3, 6) != false
        || world.canReachBody(ray.mFrom, 1, 35) != false)
        throw std::runtime_error("Jolt proposed pose or reach mismatch");
    check(3);
    const BodyFilter noDoor = [](std::uint32_t id) { return id != 3; };
    ray.mFilter = &noDoor;
    check(1);
    const BodyFilter terrainOnly = [](std::uint32_t id) { return id == 2; };
    ray.mFilter = &terrainOnly;
    check(2);
    ray.mFilter = nullptr;
    world.setEnabled(3, false);
    if (world.contactTest(probe, Sphere{ 1 }, door) || world.getBounds(door).value().mMax.mZ != 42)
        throw std::runtime_error("Disabled query body lost bounds or still participates");
    check(1);
    world.setTransform(1, { { 100, 0, 20 } });
    check(2);
    world.setTransform(1, { { 0, 0, 20 } });
    check(1);
    world.remove(1);
    check(2);
    world.setEnabled(3, true);
    check(3);

    auto detail = std::make_shared<Resource::CollisionShape>();
    detail->mRoot = Box{ { 1, 1, 2 } };
    Scene visual({ { 4, shape }, { 5, shape, { { 5, 0, 20 } } } }, {}, {},
        [detail](const Resource::CollisionShape&) { return detail; });
    if (visual.cast(ray).value().mBodyId != 5 || visual.castInteraction(ray.mFrom, ray.mTo).value().mBodyId != 4
        || !visual.hasInteractionLineOfSight(ray.mFrom, ray.mTo, 4))
        throw std::runtime_error("Visual opening blocked by the physical proxy");
    visual.setTransform(5, { { 0, 0, 20 } });
    if (visual.castInteraction(ray.mFrom, ray.mTo).value().mBodyId != 5
        || visual.hasInteractionLineOfSight(ray.mFrom, ray.mTo, 4))
        throw std::runtime_error("Moved visual mesh did not block the opening");
    visual.setEnabled(5, false);
    if (visual.castInteraction(ray.mFrom, ray.mTo).value().mBodyId != 4)
        throw std::runtime_error("Disabled visual mesh still blocks interaction");
}

void verifyJoltQueries()
{
    Physics::Jolt::Scene scene;
    Resource::CollisionShape shape;
    shape.mRoot = Physics::Box{ { 8192, 8192, 4 } };
    const auto floor = scene.add(101, shape, { { 0, 0, -4 } }, Physics::Layer::Terrain);
    const Physics::Point from{ 3.2f, 3.2f, 61 };
    const Physics::Point to{ 3.2f, 3.2f, -3 };
    const Physics::Query down{ from, to, 16, 120, false, true };
    const auto support = scene.cast(down).value();
    if (support.mBody != floor || scene.placement(floor) != 101 || support.mFraction != 1.f / 64
        || support.mNormal != Physics::Point{ 0, 0, 1 })
        throw std::runtime_error("Incorrect flat floor sweep");

    Physics::QueryFilter filter;
    filter.mMask = Physics::Layer::Door;
    if (scene.cast(down, filter))
        throw std::runtime_error("Layer exclusion failed");
    filter.mMask = Physics::Layer::All;
    filter.mIgnore = floor;
    if (scene.cast({ from, to }, filter))
        throw std::runtime_error("Body exclusion failed");

    if (scene.cast({ from, from }) || !scene.cast({ to, to, 2, 8, true })
        || scene.cast({ from, from, 2, 8, true, true }) || !scene.cast({ from, to, 2, 8 }))
        throw std::runtime_error("Stationary, overlap or capsule query failed");
    scene.remove(floor);
    if (scene.cast(down))
        throw std::runtime_error("Removed body still participates in queries");
    const auto replacement = scene.add(102, shape);
    if (replacement.mIndex != floor.mIndex || replacement == floor || scene.cast(down).value().mBody != replacement)
        throw std::runtime_error("Reused body slot retained a stale identity");
    try
    {
        scene.remove(floor);
        throw std::runtime_error("Stale handle removed replacement body");
    }
    catch (const std::invalid_argument&)
    {
    }

    Physics::Jolt::Scene other;
    if (other.add(101, shape) == floor)
        throw std::runtime_error("Body handle leaked across scenes");
    try
    {
        other.move(floor, {});
    }
    catch (const std::invalid_argument&)
    {
        return;
    }
    throw std::runtime_error("Accepted stale body handle");
}

// Replay the exact original installed cell casts, including occluders.
int compareJoltCell(const char* config)
{
    const auto world = Network::Content::loadWorld(Network::Content::readConfig(config));
    const auto& cell = world.worldContent();
    if (!cell || cell->mGeometry.empty())
        throw std::invalid_argument("No collision geometry in requested cell");

    const auto& geometry = cell->mGeometry;
    std::ifstream samples(std::filesystem::path(__FILE__).parent_path() / "references"
        / (cell->mLand ? "seyda.txt" : "census.txt"));
    Physics::Jolt::Scene candidate;
    for (const auto& body : geometry)
    {
        try
        {
            candidate.add(body.mId, *body.mShape, body.mTransform, body.mLayer, body.mScale);
        }
        catch (const std::exception&)
        {
            std::cerr << "Failed to insert placement " << body.mId << " (" << body.mShape->mFileName << ")\n";
            throw;
        }
    }

    std::cout << "Loaded " << geometry.size() << " bodies in " << cell->mCellName << '\n';
    int failed = 0;
    for (const float radius : { 0.f, 8.f })
    {
        int hitMiss = 0;
        int targets = 0;
        int distances = 0;
        int hits = 0;
        for (const auto& body : geometry)
        {
            Physics::Point from;
            float r, z, fraction;
            unsigned id, targetId;
            if (!(samples >> id >> r >> from.mX >> from.mY >> from.mZ >> z >> targetId >> fraction)
                || r != radius || id != body.mId)
                throw std::runtime_error("Missing or mismatched cell control");
            const Physics::Point to{ from.mX, from.mY, z };
            const Physics::Query query{ from, to, radius };
            std::optional<Physics::Hit> a;
            if (fraction < 1)
                a = Physics::Hit{ {}, {}, fraction, targetId };
            const auto b = candidate.cast(query);
            hits += a.has_value();
            const bool mismatch = a.has_value() != b.has_value();
            const bool target = a && b && a->mBodyId != b->mBodyId;
            const bool distance = a && b && !(std::abs(a->mFraction - b->mFraction) * (from.mZ - to.mZ) <= 0.1f);
            if ((mismatch || target || distance) && !hitMiss && !targets && !distances)
            {
                std::cout << "First difference at placement " << body.mId << " (" << body.mShape->mFileName
                          << ") from " << from.mX << ',' << from.mY << ',' << from.mZ << " to Z " << to.mZ << '\n';
                for (const auto& hit : { a, b })
                {
                    if (hit)
                        std::cout << "  id=" << hit->mBodyId.value() << " fraction=" << hit->mFraction
                                  << " normal=" << hit->mNormal.mX << ',' << hit->mNormal.mY << ',' << hit->mNormal.mZ << '\n';
                    else
                        std::cout << "  miss\n";
                }
            }
            hitMiss += mismatch;
            targets += target;
            distances += distance;
            failed += mismatch || target || distance;
        }
        std::cout << "radius=" << radius << " referenceHits=" << hits << " hitMissDifferences=" << hitMiss
                  << " targetDifferences=" << targets << " distanceDifferences=" << distances << '\n';
        if (hits == 0)
            throw std::runtime_error("Empty reference probe set");
    }
    std::string trailing;
    if (samples >> trailing)
        throw std::runtime_error("Incomplete cell replay");
    return failed ? 1 : 0;
}
