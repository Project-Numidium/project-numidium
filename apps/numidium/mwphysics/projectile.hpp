#ifndef NUMIDIUM_MWPHYSICS_PROJECTILE_H
#define NUMIDIUM_MWPHYSICS_PROJECTILE_H

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>

#ifndef NUMIDIUM_JOLT_ONLY
#include <LinearMath/btVector3.h>
#endif

#include "collisionowner.hpp"

#include <components/physics/types.hpp>

#ifndef NUMIDIUM_JOLT_ONLY
class btCollisionObject;
class btCollisionShape;
class btConvexShape;
#endif

namespace osg
{
    class Vec3f;
}

namespace MWPhysics
{
    class PhysicsTaskScheduler;
    class PhysicsSystem;

    class Projectile final : public CollisionOwner
    {
    public:
        Projectile(const MWWorld::Ptr& caster, const osg::Vec3f& position, float radius,
            PhysicsTaskScheduler* scheduler, PhysicsSystem* physicssystem);
        ~Projectile() override;

        Physics::Point queryPosition() const;
        float radius() const { return mRadius; }

#ifndef NUMIDIUM_JOLT_ONLY
        btConvexShape* getConvexShape() const { return mConvexShape; }
#endif

        void updateCollisionObjectPosition();

        bool isActive() const { return mActive.load(std::memory_order_acquire); }

        MWWorld::Ptr getTarget() const;

        MWWorld::Ptr getCaster() const;
        void setCaster(const MWWorld::Ptr& caster);
#ifndef NUMIDIUM_JOLT_ONLY
        const btCollisionObject* getCasterCollisionObject() const { return mCasterColObj; }
#endif

        void setHitWater() { mHitWater = true; }

        bool getHitWater() const { return mHitWater; }

#ifndef NUMIDIUM_JOLT_ONLY
        void hit(const btCollisionObject* target, btVector3 pos, btVector3 normal);
#endif

        void setValidTargets(const std::vector<MWWorld::Ptr>& targets);
#ifndef NUMIDIUM_JOLT_ONLY
        bool isValidTarget(const btCollisionObject* target) const;
#endif

        std::uint64_t casterOwner() const;
        bool acceptsOwner(std::uint64_t target) const;
        void hitPlacement(std::uint32_t placement, const osg::Vec3f& point, const osg::Vec3f& normal, bool water = false);

        osg::Vec3d getHitPosition() const { return mHitPosition; }
        osg::Vec3d getHitNormal() const { return mHitNormal; }

    private:
#ifndef NUMIDIUM_JOLT_ONLY
        std::unique_ptr<btCollisionShape> mShape;
        btConvexShape* mConvexShape;
#endif

        Physics::Point mQueryPosition;
        const float mRadius;
        bool mHitWater;
        std::atomic<bool> mActive;
        MWWorld::Ptr mCaster;
#ifndef NUMIDIUM_JOLT_ONLY
        const btCollisionObject* mCasterColObj;
#endif
        std::uint64_t mCasterOwner = 0;
        std::optional<std::uint32_t> mHitPlacement;
#ifndef NUMIDIUM_JOLT_ONLY
        const btCollisionObject* mHitTarget;
#endif
        osg::Vec3d mHitPosition;
        osg::Vec3d mHitNormal;
        std::vector<std::uint64_t> mValidTargets;

        mutable std::mutex mMutex;

        PhysicsSystem* mPhysics;
        PhysicsTaskScheduler* mTaskScheduler;

        Projectile(const Projectile&);
        Projectile& operator=(const Projectile&);
    };

}

#endif
