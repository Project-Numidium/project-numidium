#ifndef NUMIDIUM_MWPHYSICS_MOVEMENTSOLVER_H
#define NUMIDIUM_MWPHYSICS_MOVEMENTSOLVER_H

#include <osg/Vec3f>

#include <components/misc/constants.hpp>

class btCollisionWorld;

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
            btCollisionWorld* collisionWorld, float maxHeight, const WorkerQueries<PtrHolder>* step = nullptr);
        static bool canReachWater(const Actor& actor, float level, const WorkerQueries<PtrHolder>& step);
        static void move(
            ActorFrameData& actor, float time, const btCollisionWorld* collisionWorld, const WorldFrameData& worldData);
        static void move(ProjectileFrameData& projectile, float time, const btCollisionWorld* collisionWorld);
        static void unstuck(ActorFrameData& actor, const btCollisionWorld* collisionWorld);
    };
}

#endif
