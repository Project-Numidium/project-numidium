// One controlled input stream, compiled against each reference separately.
// Input is local desired velocity (after game rules), positions are at the feet.
#ifdef OPENMW_REFERENCE
#include <apps/openmw/mwphysics/movementsolver.hpp>
#include <apps/openmw/mwphysics/physicssystem.hpp>
#include <apps/openmw/mwphysics/trace.h>
#include <apps/openmw/mwphysics/closestnotmerayresultcallback.hpp>
#elif defined(NUMIDIUM_NATIVE)
#include <Luau/Compiler.h>
#include <lua.h>
#include <lualib.h>

#include <fstream>
#include <iterator>

#include <apps/numidium/mwphysics/closestnotmerayresultcallback.hpp>
#include <apps/numidium/mwphysics/movementsolver.hpp>
#include <apps/numidium/mwphysics/physicssystem.hpp>
#include <apps/numidium/mwphysics/trace.h>
#elif defined(NUMIDIUM_JOLT_REPLAY)
#include <components/network/content.hpp>
#include <components/physics/backend/jolt/runtime.hpp>
#include <components/physics/backend/jolt/scene.hpp>
#include <components/physics/characterworld.hpp>
#include <osg/Quat>
#include <deque>
#else
#include <components/physics/cast.hpp>
#include <components/physics/characterworld.hpp>
#endif

#ifdef NUMIDIUM_WORKER_REPLAY
#include <apps/numidium/mwphysics/workerqueries.hpp>
#include <components/physics/backend/jolt/runtime.hpp>
#endif

#ifndef NUMIDIUM_JOLT_REPLAY
#include <btBulletCollisionCommon.h>
#endif
#include <osg/Vec3f>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef NUMIDIUM_NATIVE
// These constructors are linked only into the native fixture. No TES3 world is required.
MWPhysics::ActorFrameData::ActorFrameData(btCollisionObject* hull, bool grounded, bool flying, float swimLevel)
    : mStandingOn(nullptr)
    , mIsOnGround(grounded)
    , mIsOnSlope(false)
    , mWalkingOnWater(false)
    , mInert(false)
    , mCollisionObject(hull)
    , mSwimLevel(swimLevel)
    , mSlowFall(1)
    , mWaterlevel(swimLevel + 60)
    , mHalfExtentsZ(60)
    , mOldHeight(0)
    , mStuckFrames(0)
    , mFlying(flying)
    , mWasOnGround(grounded)
    , mIsAquatic(false)
    , mWaterCollision(false)
    , mSkipCollisionDetection(false)
    , mIsPlayer(true)
{
}

MWPhysics::WorldFrameData::WorldFrameData(osg::Vec3f direction)
    : mIsInStorm(false)
    , mStormDirection(direction)
{
}
#endif

namespace
{
    using Vec = osg::Vec3f;
    using Clock = std::chrono::steady_clock;
    constexpr float dt = 1.f / 60;

    struct Scenario
    {
        std::string_view mName;
        Vec mInput;
        Vec mStart{ 0, 0, 1 };
        int mTicks = 120;
    };

#ifdef NUMIDIUM_JOLT_REPLAY
    struct Fixture
    {
        using Body = Physics::BodyHandle;
        Physics::Jolt::Scene mWorld;
        std::deque<Body> mHandles;

        static osg::Quat rotation(osg::Vec3d axis, double angle) { return osg::Quat(angle, axis); }

        Body& box(int id, osg::Vec3d center, osg::Vec3d half, osg::Quat q = {})
        {
            Resource::CollisionShape shape;
            shape.mRoot = Physics::Box{ { float(half.x()), float(half.y()), float(half.z()) } };
            return mHandles.emplace_back(mWorld.add(id, shape, { { float(center.x()), float(center.y()), float(center.z()) },
                { float(q.x()), float(q.y()), float(q.z()), float(q.w()) } }));
        }

        void move(Body body, osg::Vec3d p)
        {
            mWorld.move(body, { float(p.x()), float(p.y()), float(p.z()) });
        }

        auto cast(const Physics::Query& query) const { return mWorld.cast(query); }
    };
#else
    struct Fixture
    {
        using Body = btCollisionObject;
        static btQuaternion rotation(btVector3 axis, double angle) { return btQuaternion(axis, angle); }

        void move(Body& body, const btVector3& p)
        {
            body.getWorldTransform().setOrigin(p);
            mWorld.updateSingleAabb(&body);
        }

#if !defined(OPENMW_REFERENCE) && !defined(NUMIDIUM_NATIVE)
        auto cast(const Physics::Query& query) { return Physics::cast(mWorld, query, btBroadphaseProxy::AllFilter); }
#endif

        btDefaultCollisionConfiguration mConfig;
        btCollisionDispatcher mDispatcher{ &mConfig };
        btDbvtBroadphase mBroadphase;
        btCollisionWorld mWorld{ &mDispatcher, &mBroadphase, &mConfig };
        std::vector<std::unique_ptr<btCollisionShape>> mShapes;
        std::vector<std::unique_ptr<btCollisionObject>> mObjects;

        btCollisionObject& add(int id, std::unique_ptr<btCollisionShape> shape, btVector3 center,
            btQuaternion rotation = btQuaternion::getIdentity(), int group = 1)
        {
            auto& object = *mObjects.emplace_back(std::make_unique<btCollisionObject>());
            object.setCollisionShape(mShapes.emplace_back(std::move(shape)).get());
            object.setUserIndex(id);
            object.setWorldTransform(btTransform(rotation, center));
            mWorld.addCollisionObject(&object, group, btBroadphaseProxy::AllFilter);
            return object;
        }

        btCollisionObject& box(int id, btVector3 center, btVector3 half,
            btQuaternion rotation = btQuaternion::getIdentity())
        {
            return add(id, std::make_unique<btBoxShape>(half), center, rotation);
        }

        ~Fixture()
        {
            for (auto& body : mObjects)
                mWorld.removeCollisionObject(body.get());
        }
    };

#endif

    struct Sample
    {
        int mId = 0;
        float mFraction = 1;
        Vec mNormal;
    };

    void emit(Vec v)
    {
        std::cout << ',' << v.x() << ',' << v.y() << ',' << v.z();
    }

    // Compare geometric queries independently of the movement traces. ID zero means a miss.
    void interactions(bool trace)
    {
        Fixture fixture;
        auto& door = fixture.box(1, { 0, 40, 50 }, { 20, 2, 50 });
        fixture.box(2, { 0, 100, 60 }, { 6, 2, 6 });
        fixture.box(3, { -20, 75, 60 }, { 12, 3, 30 });
        fixture.box(4, { 20, 75, 60 }, { 12, 3, 30 });
        fixture.box(5, { 0, 60, -4 }, { 100, 100, 4 });
        const auto check = [&](std::string_view name, Vec start, Vec end, float radius, int expected) {
            Sample result;
#if defined(OPENMW_REFERENCE) || defined(NUMIDIUM_NATIVE)
            const btVector3 from(start.x(), start.y(), start.z());
            const btVector3 to(end.x(), end.y(), end.z());
            const auto hit = [&](const btCollisionObject* obj, btScalar fraction, const btVector3& normal) {
                result = { obj->getUserIndex(), static_cast<float>(fraction),
                    { static_cast<float>(normal.x()), static_cast<float>(normal.y()), static_cast<float>(normal.z()) } };
            };
            if (radius > 0)
            {
                btSphereShape shape(radius);
                btCollisionWorld::ClosestConvexResultCallback callback(from, to);
                fixture.mWorld.convexSweepTest(&shape, btTransform(btQuaternion::getIdentity(), from),
                    btTransform(btQuaternion::getIdentity(), to), callback);
                if (callback.hasHit())
                    hit(callback.m_hitCollisionObject, callback.m_closestHitFraction, callback.m_hitNormalWorld);
            }
            else if (from != to)
            {
                MWPhysics::ClosestNotMeRayResultCallback callback({}, {}, from, to);
                fixture.mWorld.rayTest(from, to, callback);
                if (callback.hasHit())
                    hit(callback.m_collisionObject, callback.m_closestHitFraction, callback.m_hitNormalWorld);
            }
#else
            const Physics::Query query{ { start.x(), start.y(), start.z() }, { end.x(), end.y(), end.z() }, radius };
            if (const auto hit = fixture.cast(query))
                result = { static_cast<int>(hit->mBodyId.value()), hit->mFraction,
                    { hit->mNormal.mX, hit->mNormal.mY, hit->mNormal.mZ } };
#endif
            if (result.mId != expected || !(result.mFraction >= 0 && result.mFraction <= 1)
                || (expected && !(std::abs(result.mNormal.length() - 1) < 0.001f)))
                throw std::runtime_error("Unexpected interaction hit: " + std::string(name));
            if (trace)
            {
                std::cout << name << ',' << result.mId << ',' << result.mFraction;
                emit(result.mNormal);
                std::cout << '\n';
            }
        };
        if (trace)
            std::cout << std::setprecision(9) << "scenario,target,fraction,nx,ny,nz\n";
        const Vec eyes(0, 0, 60);
        const Vec behind(0, 120, 60);
        check("activate-door", eyes, behind, 0, 1);
        check("camera-closed", eyes, behind, 6, 1);
        check("projectile-closed", eyes, behind, 1, 1);
        check("zero-length", eyes, eyes, 0, 0);
        check("out-of-reach", eyes, { 0, 30, 60 }, 0, 0);
        fixture.move(door, { 36, 40, 50 });
        check("activate-through-window", eyes, behind, 0, 2);
        check("sight-clear", eyes, { 0, 90, 60 }, 0, 0);
        check("sight-blocked", eyes, { 20, 100, 60 }, 0, 4);
        check("camera-opening", { -2, 0, 60 }, { -2, 120, 60 }, 9, 3);
        check("projectile-opening", eyes, behind, 1, 2);
        check("placement", { 0, 60, 25 }, { 0, 60, -10 }, 0, 5);
        fixture.move(door, { 0, 40, 50 });
        check("closed-again", eyes, behind, 0, 1);
    }

    void replay(const Scenario& scenario, bool trace, [[maybe_unused]] bool diagnoseMargin)
    {
        Fixture fixture;
        const auto name = scenario.mName;
        const bool flying = name == "levitate";
        const bool swimming = name == "swim";
        const float swimLevel = swimming ? 200.f : std::numeric_limits<float>::lowest();
        const bool grounded = !flying && !swimming && name != "fall";
        if (name == "seam")
        {
            fixture.box(1, { 0, -450, -4 }, { 512, 512, 4 });
            fixture.box(2, { 0, 574, -4 }, { 512, 512, 4 });
        }
        else
            fixture.box(1, { 0, 0, -4 }, { 8192, 8192, 4 });
        if (name == "stairs" || name == "descend")
            for (int i = 0; i < 4; ++i)
                fixture.box(2 + i, { 0, 80. + 48 * i, 8. * (i + 1) }, { 80, 24, 8. * (i + 1) });
        if (name == "step" || name == "too-high")
        {
            const double half = name == "step" ? 10 : 20;
            fixture.box(2, { 0, 192, half }, { 100, 128, half });
        }
        if (name == "wall" || name == "corner")
            fixture.box(2, { 50, 100, 80 }, { 4, 260, 80 });
        if (name == "corner")
            fixture.box(3, { 0, 100, 80 }, { 128, 4, 80 }, Fixture::rotation({ 0, 0, 1 }, -0.45));
        if (name == "ceiling")
            fixture.box(2, { 0, 0, 145 }, { 180, 180, 4 });
        if (name == "narrow" || name == "blocked")
        {
            const double offset = name == "narrow" ? 49 : 47;
            for (int side : { -1, 1 })
                fixture.box(side < 0 ? 2 : 3, { side * offset, 80, 80 }, { 32, 4, 80 });
        }
        if (name == "ramp" || name == "steep")
        {
            const double angle = (name == "ramp" ? 30 : 55) * std::numbers::pi / 180;
            fixture.box(2, { 0, 64 + 128 * std::cos(angle), 128 * std::sin(angle) - 4 },
                { 80, 128, 4 }, Fixture::rotation({ 1, 0, 0 }, angle));
        }
        Fixture::Body* platform = nullptr;
        if (name == "platform")
            platform = &fixture.box(2, { 0, 0, 12 }, { 96, 96, 4 });

#if defined(OPENMW_REFERENCE) || defined(NUMIDIUM_NATIVE)
        if (name == "water-walk")
            fixture.add(2, std::make_unique<btBoxShape>(btVector3(512, 512, 2)), { 0, 0, 18 },
                btQuaternion::getIdentity(), MWPhysics::CollisionType_Water);
        if (name == "actor-contact")
            fixture.add(2, std::make_unique<btCylinderShapeZ>(btVector3(16, 16, 60)), { 0, 90, 60 },
                btQuaternion::getIdentity(), MWPhysics::CollisionType_Actor);
        auto shape = std::make_unique<btCylinderShapeZ>(btVector3(16, 16, 60));
        if (!diagnoseMargin)
            shape->setMargin(0.001); // MWPhysics::Actor
        auto& hull = fixture.add(100, std::move(shape), { 0, 0, 61 }, btQuaternion::getIdentity(),
            MWPhysics::CollisionType_Actor);
        MWPhysics::ActorFrameData actor(&hull, grounded, flying, swimLevel);
        const MWPhysics::WorldFrameData world(Vec{});
#else
        Physics::CharacterSettings settings;
        settings.mExtraSteps = true;
        Physics::CharacterMotion actor;
        actor.mIsOnGround = grounded;
        actor.mFlying = flying;
        actor.mSwimLevel = swimLevel;
        const Physics::Cast cast = [&](const Physics::Query& query) {
            return fixture.cast(query);
        };
        const Physics::SweepWorld world(cast, settings, {});
#endif
        actor.mPosition = scenario.mStart;
        bool leftFloor = false;
        bool landed = false;
        float apex = actor.mPosition.z();
        for (int tick = 0; tick < scenario.mTicks; ++tick)
        {
            if (platform)
            {
                fixture.move(*platform, { 0, 0, 12. + 0.1 * tick });
            }
            const Vec before = actor.mPosition;
            Vec input = scenario.mInput;
            if (tick && input.z() > 0 && !flying && !swimming)
                input.set(0, 0, 0);
            if (name == "air-control" && tick > 5)
                input.set(60, 0, 0);
            actor.mStandingOn = {};
            const Vec from = before + Vec(0, 0, 60);
            const Vec to = from - Vec(0, 0, 64);
            Sample support;
            int standing = 0;
#if defined(OPENMW_REFERENCE) || defined(NUMIDIUM_NATIVE)
            hull.getWorldTransform().setOrigin({ from.x(), from.y(), from.z() });
            fixture.mWorld.updateSingleAabb(&hull);
            MWPhysics::ActorTracer probe;
            probe.doTrace(&hull, from, to, &fixture.mWorld);
            if (probe.mHitObject)
                support = { probe.mHitObject->getUserIndex(), probe.mFraction, probe.mPlaneNormal };
            actor.mMovement = input;
            if (name == "unstuck")
                MWPhysics::MovementSolver::unstuck(actor, &fixture.mWorld);
            const auto start = Clock::now();
            MWPhysics::MovementSolver::move(actor, dt, &fixture.mWorld, world);
            const auto end = Clock::now();
            if (actor.mStandingOn)
                standing = actor.mStandingOn->getUserIndex();
            if (name == "water-walk" && (!actor.mWalkingOnWater || standing != 2))
                throw std::runtime_error("Lost the supporting water plane");
            if (name == "unstuck" && actor.mPosition.z() < 0)
                throw std::runtime_error("Actor remained inside the floor");
            if (name == "actor-contact" && (actor.mPosition.y() > 58.1f || (tick == 119 && actor.mPosition.y() < 55)))
                throw std::runtime_error("Actor collision did not stop at the other hull");
#else
            if (const auto hit = cast({ { from.x(), from.y(), from.z() }, { to.x(), to.y(), to.z() },
                    settings.mRadius, settings.mHeight, false, true }))
                support = { static_cast<int>(hit->mBodyId.value()), hit->mFraction,
                    { hit->mNormal.mX, hit->mNormal.mY, hit->mNormal.mZ } };
            // This path isolates the shared solver, retaining its slope state across ticks.
            const auto start = Clock::now();
            const auto velocity = Physics::characterVelocity(actor, input, 0, 0);
            Physics::moveCharacter(world, settings, actor, velocity, dt);
            const auto end = Clock::now();
#ifdef NUMIDIUM_JOLT_REPLAY
            if (actor.mStandingOn)
                standing = static_cast<int>(fixture.mWorld.placement(actor.mStandingOn));
#else
            standing = -1; // The raw Bullet reference fixture supplies placement IDs but no Scene handles.
#endif
#endif
            if (!std::isfinite(actor.mPosition.length2()) || !std::isfinite(actor.mInertia.length2())
                || !std::isfinite(support.mNormal.length2()) || !(support.mFraction >= 0 && support.mFraction <= 1))
                throw std::runtime_error("Non-finite motion or invalid support sweep");
            leftFloor |= !actor.mIsOnGround;
            landed |= leftFloor && actor.mIsOnGround;
            apex = std::max(apex, actor.mPosition.z());
            if (trace)
            {
                std::cout << name << ',' << tick;
                emit(input);
                emit(actor.mPosition);
                emit((actor.mPosition - before) / dt);
                emit(actor.mInertia);
                std::cout << ',' << actor.mIsOnGround << ',' << actor.mIsOnSlope << ',' << standing << ','
                          << support.mId << ',' << support.mFraction;
                emit(support.mNormal);
                std::cout << ',' << std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count() << '\n';
            }
        }
        if (((name == "jump" || name == "moving-jump" || name == "air-control" || name == "fall") && !landed)
            || (name == "jump" && apex < 40) || (name == "ceiling" && apex > 21.1f)
            || (name == "step" && actor.mPosition.z() < 20) || (name == "too-high" && actor.mPosition.y() >= 64)
            || (name == "narrow" && actor.mPosition.y() < 120) || (name == "blocked" && actor.mPosition.y() >= 80)
            || (name == "wall" && (actor.mPosition.x() > 30.1f || actor.mPosition.y() < 100)))
            throw std::runtime_error("Physics scenario failed: " + std::string(name));
    }

#if defined(OPENMW_REFERENCE) || defined(NUMIDIUM_NATIVE) || defined(NUMIDIUM_JOLT_REPLAY)
#if defined(OPENMW_REFERENCE) || defined(NUMIDIUM_NATIVE)
#ifdef NUMIDIUM_WORKER_REPLAY
    // Drive the same ActorWorld dispatch as the graphical scheduler without a TES3
    // world, native collision object, rendering loop or changes to the live game.
    void workerSolver(bool crossing)
    {
        using namespace MWPhysics;
        const WorldFrameData world(Vec{});
        std::cout << std::setprecision(9) << "startY,tick,x,y,z,ground,GetStandingPC_A,GetStandingPC_B\n";
        for (float y : { -32.f, -0.125f, 0.f, 0.125f, 32.f })
        {
            if (crossing && y != 0)
                continue;
            PtrHolder player({}, {}), a({}, {}), b({}, {});
            ClientQueries<PtrHolder> registry(Physics::Jolt::createWorldQueries("solver-fixture"));
            Resource::CollisionShape shape;
            const float size = crossing ? 512.f : 32.f;
            const float seam = crossing ? 62.f : 0.f;
            shape.mRoot = Physics::Box{ { crossing ? 512.f : 64.f, size, 4 } };
            registry.add(a, CollisionType_World, CollisionType_Actor, shape, { { 0, seam - size, -4 } });
            registry.add(b, CollisionType_World, CollisionType_Actor, shape, { { 0, seam + size, -4 } });
            registry.sync(player, CollisionType_Actor, CollisionType_World, { { 0, y, 61 } }, { 16, 16, 60 }, true);
            WorkerQueries<PtrHolder> step(registry, {});
            ActorFrameData actor(nullptr, true, false, std::numeric_limits<float>::lowest());
            actor.mOwner = &player;
            actor.mStep = &step;
            actor.mPosition = { 0, y, 1 };
            for (int tick = 0; tick < (crossing ? 120 : 3); ++tick)
            {
                actor.mStandingPlacement = {};
                actor.mMovement = { 0, crossing ? 100.f : 0.f, 0 };
                step.publish(player, { { actor.mPosition.x(), actor.mPosition.y(), actor.mPosition.z() + 60 } });
                MovementSolver::move(actor, dt, nullptr, world);
                const auto* owner = step.owner(actor.mStandingPlacement);
                if (!actor.mIsOnGround || (owner != &a && owner != &b)
                    || registry.resolve(actor.mStandingPlacement.mIndex) != owner)
                    throw std::runtime_error("Missing worker standing placement");
                const auto& p = actor.mPosition;
                std::cout << y << ',' << tick << ',' << p.x() << ',' << p.y() << ',' << p.z() << ','
                          << actor.mIsOnGround << ',' << (owner == &a) << ',' << (owner == &b) << '\n';
            }
            if (!crossing && y == -32)
            {
                actor.mPosition = { 0, y, -4 };
                actor.mMovement = { 0, 90, 0 };
                MovementSolver::unstuck(actor, nullptr);
                if (!(actor.mPosition.z() >= 0))
                    throw std::runtime_error("Worker failed to recover from the floor");
            }
        }
    }
#endif

    void workerControl()
    {
        for (const std::string_view name : { "self", "toward", "away", "ignored", "rotated", "support" })
        {
            Fixture fixture;
            const bool box = name == "rotated";
            std::unique_ptr<btConvexShape> shape;
            if (box)
                shape = std::make_unique<btBoxShape>(btVector3(1, 3, 4));
            else
                shape = std::make_unique<btCylinderShapeZ>(btVector3(2, 2, 4));
            shape->setMargin(0.001);
            const auto rotation = btQuaternion(btVector3(0, 0, 1), box ? std::numbers::pi / 2 : 0.);
            auto& me = fixture.add(100, std::move(shape), { 0, 0, 5 }, rotation, MWPhysics::CollisionType_Actor);
            if (name == "toward" || name == "away" || name == "ignored")
            {
                auto& other = fixture.add(3, std::make_unique<btCylinderShapeZ>(btVector3(2, 2, 4)), { 3, 0, 5 },
                    btQuaternion::getIdentity(), MWPhysics::CollisionType_Actor);
                if (name == "ignored")
                    other.getBroadphaseHandle()->m_collisionFilterMask = MWPhysics::CollisionType_World;
            }
            fixture.box(1, { 10, 0, 5 }, { 1, 12, 10 });
            fixture.box(2, { 0, 0, -2 }, { 32, 32, 2 });
            MWPhysics::ActorTracer trace;
            const Vec end = name == "support" ? Vec(0, 0, -59) : Vec(name == "away" ? -20.f : 20.f, 0, 5);
            trace.doTrace(&me, { 0, 0, 5 }, end, &fixture.mWorld, name == "support");
            const int id = trace.mHitObject ? trace.mHitObject->getUserIndex() : 0;
            std::cout << name << ',' << id << ',' << trace.mFraction << ',' << trace.mEndPos.x() << ','
                      << trace.mEndPos.z() << ',' << trace.mPlaneNormal.x() << ',' << trace.mPlaneNormal.z() << '\n';
        }
    }
#endif

    // Query both named placements after the move. A separate support ray is not
    // the actor's standing identity. Neither observer can affect the next tick.
    void standingSeam([[maybe_unused]] const char* module)
    {
#ifdef NUMIDIUM_NATIVE
        std::unique_ptr<lua_State, decltype(&lua_close)> state(luaL_newstate(), lua_close);
        auto* lua = state.get();
        if (module)
        {
            std::ifstream file(module);
            if (!file)
                throw std::runtime_error("Cannot open MWScript queries module");
            const std::string source((std::istreambuf_iterator<char>(file)), {});
            luaL_openlibs(lua);
            luaL_sandbox(lua);
            luaL_sandboxthread(lua);
            const auto bytecode = Luau::compile("local register = (function()\n" + source + R"(
end)()
local service = {}
function service:RegisterFunction(name, callback)
    self[name] = callback
end
register(service)
local vector = {}
function vector.__sub(a, b)
    return { Magnitude = math.sqrt((a.X - b.X)^2 + (a.Y - b.Y)^2 + (a.Z - b.Z)^2) }
end
local function at(x, y, z)
    return { Parent = "cell", Position = setmetatable({ X = x, Y = y, Z = z }, vector) }
end
local a, b = at(0, -32, -4), at(0, 32, -4)
return function(x, y, z)
    local player = at(x, y, z)
    local function flag(target)
        return service.GetStandingPC({
            Target = target, Actor = player,
            Resolve = function(_, id)
                assert(id == "player")
                return player
            end,
        })
    end
    return flag(a), flag(b)
end
)");
            if (luau_load(lua, "=standing", bytecode.data(), bytecode.size(), 0) || lua_pcall(lua, 0, 1, 0))
                throw std::runtime_error(lua_tostring(lua, -1));
        }
#endif
        std::cout << std::setprecision(9) << "startY,tick,x,y,z,ground,GetStandingPC_A,GetStandingPC_B";
        if (module)
            std::cout << ",v2_A,v2_B";
        std::cout << '\n';
        for (float y : { -32.f, -0.125f, 0.f, 0.125f, 32.f })
        {
            Fixture fixture;
            const auto& a = fixture.box(1, { 0, -32, -4 }, { 64, 32, 4 });
            const auto& b = fixture.box(2, { 0, 32, -4 }, { 64, 32, 4 });
#ifdef NUMIDIUM_JOLT_REPLAY
            Physics::CharacterSettings settings;
            settings.mExtraSteps = true;
            Physics::CharacterMotion actor;
            actor.mIsOnGround = true;
            actor.mSwimLevel = std::numeric_limits<float>::lowest();
            const Physics::Cast cast = [&](const Physics::Query& query) { return fixture.cast(query); };
            const Physics::SweepWorld world(cast, settings, {});
#else
            auto shape = std::make_unique<btCylinderShapeZ>(btVector3(16, 16, 60));
            shape->setMargin(0.001);
            auto& hull = fixture.add(100, std::move(shape), { 0, y, 61 }, btQuaternion::getIdentity(),
                MWPhysics::CollisionType_Actor);
            MWPhysics::ActorFrameData actor(&hull, true, false, std::numeric_limits<float>::lowest());
            const MWPhysics::WorldFrameData world(Vec{});
#endif
            actor.mPosition = { 0, y, 1 };
            for (int tick = 0; tick < 3; ++tick)
            {
                actor.mStandingOn = {};
#ifdef NUMIDIUM_JOLT_REPLAY
                Physics::moveCharacter(world, settings, actor, {}, dt);
                const bool onA = actor.mStandingOn == a;
                const bool onB = actor.mStandingOn == b;
#else
                hull.getWorldTransform().setOrigin({ actor.mPosition.x(), actor.mPosition.y(), actor.mPosition.z() + 60 });
                fixture.mWorld.updateSingleAabb(&hull);
                actor.mMovement = {};
                MWPhysics::MovementSolver::move(actor, dt, &fixture.mWorld, world);
                const bool onA = actor.mStandingOn == &a;
                const bool onB = actor.mStandingOn == &b;
#endif
                const auto& p = actor.mPosition;
                std::cout << y << ',' << tick << ',' << p.x() << ',' << p.y() << ',' << p.z() << ','
                          << actor.mIsOnGround << ',' << onA << ',' << onB;
#ifdef NUMIDIUM_NATIVE
                if (module)
                {
                    lua_pushvalue(lua, 1);
                    lua_pushnumber(lua, p.x());
                    lua_pushnumber(lua, p.y());
                    lua_pushnumber(lua, p.z());
                    if (lua_pcall(lua, 3, 2, 0))
                        throw std::runtime_error(lua_tostring(lua, -1));
                    if (!lua_isboolean(lua, -2) || !lua_isboolean(lua, -1))
                        throw std::runtime_error("Missing GetStandingPC flags");
                    std::cout << ',' << lua_toboolean(lua, -2) << ',' << lua_toboolean(lua, -1);
                    lua_pop(lua, 2);
                }
#endif
                std::cout << '\n';
                if (!actor.mIsOnGround || onA == onB || (y == -32 && !onA) || (y == 32 && !onB))
                    throw std::runtime_error("Invalid standing placement");
            }
        }
    }
#endif
}

static void runScenarios(bool trace, bool diagnoseMargin)
{
    if (trace)
        std::cout << std::setprecision(std::numeric_limits<float>::max_digits10)
                  << "scenario,tick,ix,iy,iz,x,y,z,vx,vy,vz,inertia_x,inertia_y,inertia_z,ground,slope,"
                     "standing,support,fraction,nx,ny,nz,solver_ns\n";
    const Scenario scenarios[] = {
        { "walk", { 0, 90, 0 } },
        { "run", { 0, 240, 0 } },
        { "strafe", { 90, 0, 0 } },
        { "diagonal", { 64, 64, 0 } },
        { "jump", { 0, 0, 270 } },
        { "moving-jump", { 0, 120, 270 } },
        { "air-control", { 0, 0, 270 } },
        { "fall", {}, { 0, 0, 320 } },
        { "levitate", { 0, 60, 45 }, { 0, 0, 50 } },
        { "swim", { 0, 60, 45 }, { 0, 0, 140 } },
        { "stairs", { 0, 100, 0 } },
        { "descend", { 0, -100, 0 }, { 0, 220, 65 } },
        { "step", { 0, 100, 0 } },
        { "too-high", { 0, 100, 0 } },
        { "wall", { 90, 90, 0 } },
        { "corner", { 90, 90, 0 } },
        { "ceiling", { 0, 0, 270 } },
        { "narrow", { 0, 100, 0 } },
        { "blocked", { 0, 100, 0 } },
        { "seam", { 0, 100, 0 } },
        { "ramp", { 0, 100, 0 } },
        { "steep", { 0, 100, 0 } },
        { "platform", {}, { 0, 0, 17 } },
        { "sustained", { 0, 90, 0 }, { 0, 0, 1 }, 3600 },
    };
    for (const auto& scenario : scenarios)
        replay(scenario, trace, diagnoseMargin);
}

#ifdef NUMIDIUM_JOLT_ONLY_SERVER
void verifyJoltQueries();
void verifyJoltRuntime();
void verifyPhysics();

int main()
{
    try
    {
        verifyJoltQueries();
        verifyJoltRuntime();
        verifyPhysics();
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
#elif defined(NUMIDIUM_JOLT_REPLAY)
int compareJoltCell(const char* config);
int compareJoltProbes(const char* config);
void verifyJoltPrediction();
void traceWorkerStanding();
void verifyJoltQueries();
void verifyJoltRuntime();
void verifyPhysics();
void verifyInterior(const Network::Content::Config& config);
void verifyTerrainParity(const char* config);

int main(int argc, char** argv)
{
    try
    {
        verifyJoltQueries();
        if (argc == 2 && std::string_view(argv[1]) == "--standing-worker")
        {
            traceWorkerStanding();
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--standing")
        {
            standingSeam(nullptr);
            return 0;
        }
        if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "--physics")
        {
            Physics::Jolt::enableWorldQueries();
            if (argc == 2)
                verifyPhysics();
            else
                verifyInterior(Network::Content::readConfig(argv[2]));
            return 0;
        }
        if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "--terrain")
        {
            verifyTerrainParity(argc == 3 ? argv[2] : nullptr);
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--runtime")
        {
            verifyJoltRuntime();
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--prediction")
        {
            verifyJoltPrediction();
            return 0;
        }
        if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "--probes")
            return compareJoltProbes(argc == 3 ? argv[2] : nullptr);
        if (argc == 3 && std::string_view(argv[1]) == "--cell")
            return compareJoltCell(argv[2]);
        if (argc == 2 && std::string_view(argv[1]) == "--interactions")
            interactions(true);
        else if (argc == 1)
            runScenarios(true, false);
        else
            throw std::invalid_argument("Expected no arguments, --interactions, --prediction, --runtime, --physics [CONFIG], --terrain [CONFIG], --probes [CONFIG] or --cell CONFIG");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
#elif defined(OPENMW_REFERENCE) || defined(NUMIDIUM_NATIVE)
int main(int argc, char** argv)
{
    try
    {
        if (argc == 2 && std::string_view(argv[1]) == "--interactions")
        {
            interactions(true);
            return 0;
        }
#ifdef NUMIDIUM_WORKER_REPLAY
        if (argc == 2 && (std::string_view(argv[1]) == "--worker-solver" || std::string_view(argv[1]) == "--crossing"))
        {
            workerSolver(std::string_view(argv[1]) == "--crossing");
            return 0;
        }
#endif
        if (argc == 2 && std::string_view(argv[1]) == "--worker")
        {
            workerControl();
            return 0;
        }
#ifdef NUMIDIUM_NATIVE
        if (argc == 3 && std::string_view(argv[1]) == "--standing-v2")
        {
            standingSeam(argv[2]);
            return 0;
        }
#endif
        if (argc == 2 && std::string_view(argv[1]) == "--standing")
        {
            standingSeam(nullptr);
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--extra-motion")
        {
            std::cout << std::setprecision(9);
            replay({ "water-walk", { 0, 90, 0 }, { 0, 0, 21 } }, true, false);
            replay({ "unstuck", { 0, 90, 0 }, { 0, 0, -4 } }, true, false);
            replay({ "actor-contact", { 0, 90, 0 } }, true, false);
            return 0;
        }
        if (argc > 2 || (argc == 2 && std::string_view(argv[1]) != "--diagnose-default-margin"))
            throw std::invalid_argument("Expected no arguments or --diagnose-default-margin");
        if (argc == 2)
            std::cerr << "Diagnostic only. Using Bullet's default hull margin.\n";
        interactions(false);
        runScenarios(true, argc == 2);
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
#else
void verifyPhysicsInteractions()
{
    interactions(true);
}

#endif

#if !defined(OPENMW_REFERENCE) && !defined(NUMIDIUM_NATIVE)
void verifyPhysicsParity(bool trace)
{
    interactions(false);
    runScenarios(trace, false);
}
#endif
