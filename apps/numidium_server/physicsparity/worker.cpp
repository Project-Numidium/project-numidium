#include <apps/numidium/mwphysics/movementsolver.hpp>
#include <apps/numidium/mwphysics/physicssystem.hpp>
#include <apps/numidium/mwphysics/workerqueries.hpp>
#include <components/physics/backend/jolt/runtime.hpp>

#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>

#ifdef NUMIDIUM_JOLT_ONLY
MWPhysics::ActorFrameData::ActorFrameData(bool grounded, bool flying, float swimLevel)
    : mIsOnGround(grounded)
    , mIsOnSlope(false)
    , mWalkingOnWater(false)
    , mInert(false)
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

namespace PhysicsParity
{
    // Drive the same ActorWorld dispatch as the graphical scheduler without a TES3
    // world, native collision object, rendering loop or changes to the live game.
    void workerSolver(bool crossing)
    {
        using namespace MWPhysics;
        constexpr float dt = 1.f / 60;
        const WorldFrameData world(osg::Vec3f{});
        std::optional<PtrHolder> slot;
        const auto id = slot.emplace(MWWorld::Ptr{}, osg::Vec3f{}).identity();
        slot->updatePtr({});
        if (!id || id != slot->identity() || id == slot.emplace(MWWorld::Ptr{}, osg::Vec3f{}).identity())
            throw std::runtime_error("Collision owner identity changed or was reused");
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
#ifdef NUMIDIUM_JOLT_ONLY
            ActorFrameData actor(true, false, std::numeric_limits<float>::lowest());
#else
            ActorFrameData actor(nullptr, true, false, std::numeric_limits<float>::lowest());
#endif
            actor.mOwner = &player;
            actor.mStep = &step;
            actor.mPosition = { 0, y, 1 };
            for (int tick = 0; tick < (crossing ? 120 : 3); ++tick)
            {
                actor.mStandingPlacement = {};
                actor.mMovement = { 0, crossing ? 100.f : 0.f, 0 };
                step.publish(player, { { actor.mPosition.x(), actor.mPosition.y(), actor.mPosition.z() + 60 } });
#ifdef NUMIDIUM_JOLT_ONLY
                MovementSolver::move(actor, dt, world);
#else
                MovementSolver::move(actor, dt, nullptr, world);
#endif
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
#ifdef NUMIDIUM_JOLT_ONLY
                MovementSolver::unstuck(actor);
#else
                MovementSolver::unstuck(actor, nullptr);
#endif
                if (!(actor.mPosition.z() >= 0))
                    throw std::runtime_error("Worker failed to recover from the floor");
            }
        }
    }
}

#ifdef NUMIDIUM_JOLT_ONLY
int main(int argc, char** argv)
{
    try
    {
        if (argc != 2 || (std::string_view(argv[1]) != "--worker-solver" && std::string_view(argv[1]) != "--crossing"))
            return 2;
        Physics::Jolt::enableWorldQueries();
        PhysicsParity::workerSolver(std::string_view(argv[1]) == "--crossing");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
#endif
