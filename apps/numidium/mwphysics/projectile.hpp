#ifndef NUMIDIUM_MWPHYSICS_PROJECTILE_H
#define NUMIDIUM_MWPHYSICS_PROJECTILE_H

#include <atomic>
#include <components/misc/vector.hpp>
#include <memory>
#include <mutex>
#include <optional>

#include "collisionowner.hpp"

#include <components/physics/types.hpp>



namespace MWPhysics
{
    class PhysicsTaskScheduler;
    class PhysicsSystem;

    class Projectile final : public CollisionOwner
    {
    public:
        Projectile(const MWWorld::Ptr& caster, const Misc::Vec3f& position, float radius,
            PhysicsTaskScheduler* scheduler, PhysicsSystem* physicssystem);
        ~Projectile() override;

        Physics::Point queryPosition() const;
        float radius() const { return mRadius; }


        void updateCollisionObjectPosition();

        bool isActive() const { return mActive.load(std::memory_order_acquire); }

        MWWorld::Ptr getTarget() const;

        MWWorld::Ptr getCaster() const;
        void setCaster(const MWWorld::Ptr& caster);

        void setHitWater() { mHitWater = true; }

        bool getHitWater() const { return mHitWater; }


        void setValidTargets(const std::vector<MWWorld::Ptr>& targets);

        std::uint64_t casterOwner() const;
        bool acceptsOwner(std::uint64_t target) const;
        void hitPlacement(
            std::uint32_t placement, const Misc::Vec3f& point, const Misc::Vec3f& normal, bool water = false);

        Misc::Vec3d getHitPosition() const { return mHitPosition; }
        Misc::Vec3d getHitNormal() const { return mHitNormal; }

    private:

        Physics::Point mQueryPosition;
        const float mRadius;
        bool mHitWater;
        std::atomic<bool> mActive;
        MWWorld::Ptr mCaster;
        std::uint64_t mCasterOwner = 0;
        std::optional<std::uint32_t> mHitPlacement;
        Misc::Vec3d mHitPosition;
        Misc::Vec3d mHitNormal;
        std::vector<std::uint64_t> mValidTargets;

        mutable std::mutex mMutex;

        PhysicsSystem* mPhysics;
        PhysicsTaskScheduler* mTaskScheduler;

        Projectile(const Projectile&);
        Projectile& operator=(const Projectile&);
    };

}

#endif
