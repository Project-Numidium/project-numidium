#include <apps/numidium/mwphysics/movementsolver.hpp>
#include <apps/numidium/mwphysics/physicssystem.hpp>
#include <apps/numidium/mwphysics/workerqueries.hpp>
#include <components/misc/vector.hpp>
#include <components/physics/backend/jolt/runtime.hpp>

#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>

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

MWPhysics::WorldFrameData::WorldFrameData(Misc::Vec3f direction)
    : mIsInStorm(false)
    , mStormDirection(direction)
{
}

namespace PhysicsParity
{
    // Drive the same ActorWorld dispatch as the graphical scheduler without a TES3
    // world, native collision object, rendering loop or changes to the live game.
    void extraMotion()
    {
        using namespace MWPhysics;
        const WorldFrameData world(Misc::Vec3f{});
        for (std::string_view name : { "water-walk", "unstuck", "actor-contact" })
        {
            PtrHolder player({}, {}), floor({}, {}), other({}, {});
            ClientQueries<PtrHolder> registry(Physics::WorldQueries::create("solver-fixture"));
            Resource::CollisionShape shape;
            shape.mRoot = Physics::Box{ { 8192, 8192, 4 } };
            registry.add(floor, CollisionType_World, CollisionType_Actor, shape, { { 0, 0, -4 } });
            registry.sync(player, CollisionType_Actor, CollisionType_World | CollisionType_Actor | CollisionType_Water,
                { { 0, 0, 61 } }, { 16, 16, 60 }, true);
            if (name == "actor-contact")
                registry.sync(other, CollisionType_Actor, CollisionType_Actor, { { 0, 90, 60 } }, { 16, 16, 60 }, true);
            WorkerQueries<PtrHolder> step(registry, name == "water-walk" ? std::optional<float>(20) : std::nullopt);
            ActorFrameData actor(true, false, std::numeric_limits<float>::lowest());
            actor.mOwner = &player;
            actor.mStep = &step;
            actor.mPosition = { 0, 0, name == "water-walk" ? 21.f : name == "unstuck" ? -4.f : 1.f };
            for (int tick = 0; tick < 120; ++tick)
            {
                actor.mMovement = { 0, 90, 0 };
                actor.mStandingPlacement = {};
                step.publish(player, { { 0, actor.mPosition.y(), actor.mPosition.z() + 60 } });
                if (name == "unstuck")
                    MovementSolver::unstuck(actor);
                MovementSolver::move(actor, 1.f / 60, world);
                if (name == "water-walk" && (!actor.mWalkingOnWater || !actor.mStandingPlacement
                        || step.owner(actor.mStandingPlacement)))
                    throw std::runtime_error("Lost the supporting water plane");
                if (name == "unstuck" && actor.mPosition.z() < 0)
                    throw std::runtime_error("Actor remained inside the floor");
                if (name == "actor-contact" && (actor.mPosition.y() > 58.1f || (tick == 119 && actor.mPosition.y() < 55)))
                    throw std::runtime_error("Actor collision did not stop at the other hull");
            }
        }
    }

    void workerSolver(bool crossing)
    {
        using namespace MWPhysics;
        constexpr float dt = 1.f / 60;
        const WorldFrameData world(Misc::Vec3f{});
        std::optional<PtrHolder> slot;
        const auto id = slot.emplace(MWWorld::Ptr{}, Misc::Vec3f{}).identity();
        slot->updatePtr({});
        if (!id || id != slot->identity() || id == slot.emplace(MWWorld::Ptr{}, Misc::Vec3f{}).identity())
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
            ActorFrameData actor(true, false, std::numeric_limits<float>::lowest());
            actor.mOwner = &player;
            actor.mStep = &step;
            actor.mPosition = { 0, y, 1 };
            for (int tick = 0; tick < (crossing ? 120 : 3); ++tick)
            {
                actor.mStandingPlacement = {};
                actor.mMovement = { 0, crossing ? 100.f : 0.f, 0 };
                step.publish(player, { { actor.mPosition.x(), actor.mPosition.y(), actor.mPosition.z() + 60 } });
                MovementSolver::move(actor, dt, world);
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
                MovementSolver::unstuck(actor);
                if (!(actor.mPosition.z() >= 0))
                    throw std::runtime_error("Worker failed to recover from the floor");
            }
        }
    }
}

int main(int argc, char** argv)
{
    try
    {
        if (argc == 2 && std::string_view(argv[1]) == "--extra-motion")
        {
            PhysicsParity::extraMotion();
            return 0;
        }
        if (argc != 2 || (std::string_view(argv[1]) != "--worker-solver" && std::string_view(argv[1]) != "--crossing"))
            return 2;
        PhysicsParity::workerSolver(std::string_view(argv[1]) == "--crossing");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
