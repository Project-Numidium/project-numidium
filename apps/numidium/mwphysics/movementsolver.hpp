#ifndef NUMIDIUM_MWPHYSICS_MOVEMENTSOLVER_H
#define NUMIDIUM_MWPHYSICS_MOVEMENTSOLVER_H

#include <osg/Vec3f>

#include <components/misc/constants.hpp>

#ifndef NUMIDIUM_JOLT_ONLY
class btCollisionWorld;
#endif

namespace MWWorld
{
    class Ptr;
}

namespace MWPhysics
{
    template <class Vec3>
    static bool isWalkableSlope(const Vec3& normal)
    {
        static const float sMaxSlopeCos = std::cos(osg::DegreesToRadians(Constants::sMaxSlope));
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
        static osg::Vec3f traceDown(const MWWorld::Ptr& ptr, const osg::Vec3f& position, Actor* actor,
#ifdef NUMIDIUM_JOLT_ONLY
            float maxHeight, const WorkerQueries<PtrHolder>* step = nullptr);
#else
            btCollisionWorld* collisionWorld, float maxHeight, const WorkerQueries<PtrHolder>* step = nullptr);
#endif
        static bool canReachWater(const Actor& actor, float level, const WorkerQueries<PtrHolder>& step);
        static void move(
#ifdef NUMIDIUM_JOLT_ONLY
            ActorFrameData& actor, float time, const WorldFrameData& worldData);
#else
            ActorFrameData& actor, float time, const btCollisionWorld* collisionWorld, const WorldFrameData& worldData);
#endif
#ifdef NUMIDIUM_JOLT_ONLY
        static void move(ProjectileFrameData& projectile, float time);
#else
        static void move(ProjectileFrameData& projectile, float time, const btCollisionWorld* collisionWorld);
#endif
#ifdef NUMIDIUM_JOLT_ONLY
        static void unstuck(ActorFrameData& actor);
#else
        static void unstuck(ActorFrameData& actor, const btCollisionWorld* collisionWorld);
#endif
    };
}

#endif
