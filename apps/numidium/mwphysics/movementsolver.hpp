#ifndef NUMIDIUM_MWPHYSICS_MOVEMENTSOLVER_H
#define NUMIDIUM_MWPHYSICS_MOVEMENTSOLVER_H

#include <components/misc/constants.hpp>
#include <components/misc/vector.hpp>
#include <glm/trigonometric.hpp>

namespace MWWorld
{
    class Ptr;
}

namespace MWPhysics
{
    template <class Vec3>
    static bool isWalkableSlope(const Vec3& normal)
    {
        static const float sMaxSlopeCos = std::cos(glm::radians(Constants::sMaxSlope));
        return (normal.z() > sMaxSlopeCos);
    }

    class Actor;
    class PtrHolder;
    template <class Owner>
    class WorkerQueries;
    struct ActorFrameData;
    struct ProjectileFrameData;
    struct WorldFrameData;

    class MovementSolver
    {
    public:
        static Misc::Vec3f traceDown(const MWWorld::Ptr& ptr, const Misc::Vec3f& position, Actor* actor,
            float maxHeight, const WorkerQueries<PtrHolder>* step = nullptr);
        static bool canReachWater(const Actor& actor, float level, const WorkerQueries<PtrHolder>& step);
        static void move(
            ActorFrameData& actor, float time, const WorldFrameData& worldData);
        static void move(ProjectileFrameData& projectile, float time);
        static void unstuck(ActorFrameData& actor);
    };
}

#endif
