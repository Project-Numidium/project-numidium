#include <algorithm>
#include <components/misc/vector.hpp>
#include <memory>

#include <components/misc/convert.hpp>

#include "actor.hpp"
#include "collisiontype.hpp"
#include "mtphysics.hpp"
#include "object.hpp"
#include "projectile.hpp"

namespace MWPhysics
{
    Projectile::Projectile(const MWWorld::Ptr& caster, const Misc::Vec3f& position, float radius,
        PhysicsTaskScheduler* scheduler, PhysicsSystem* physicssystem)
        : CollisionOwner(MWWorld::Ptr(), position)
        , mRadius(radius)
        , mHitWater(false)
        , mActive(true)
        , mPhysics(physicssystem)
        , mTaskScheduler(scheduler)
    {

        mPosition = position;
        mPreviousPosition = position;
        mSimulationPosition = position;
        setCaster(caster);


        updateCollisionObjectPosition();
    }

    Projectile::~Projectile()
    {
        if (!mActive)
            mPhysics->reportCollision(mHitPosition, mHitNormal);
    }

    void Projectile::updateCollisionObjectPosition()
    {
        std::scoped_lock lock(mMutex);
        mQueryPosition = { static_cast<float>(mPosition.x()), static_cast<float>(mPosition.y()),
            static_cast<float>(mPosition.z()) };
    }

    Physics::Point Projectile::queryPosition() const
    {
        std::scoped_lock lock(mMutex);
        return mQueryPosition;
    }

    void Projectile::hitPlacement(
        std::uint32_t placement, const Misc::Vec3f& point, const Misc::Vec3f& normal, bool water)
    {
        std::scoped_lock lock(mMutex);
        if (!mActive.load(std::memory_order_relaxed))
            return;
        mHitPlacement = placement;
        mHitWater = water;
        mHitPosition = point;
        mHitNormal = normal;
        mActive.store(false, std::memory_order_release);
    }

    MWWorld::Ptr Projectile::getTarget() const
    {
        assert(!mActive);
        if (mHitPlacement)
            return mPhysics->placementPtr(*mHitPlacement);
        throw std::logic_error("Projectile impact missing its placement");
    }

    MWWorld::Ptr Projectile::getCaster() const
    {
        return mCaster;
    }

    void Projectile::setCaster(const MWWorld::Ptr& caster)
    {
        const CollisionOwner* owner = mPhysics->getActor(caster);
        if (!owner)
            owner = mPhysics->getObject(caster);
        std::scoped_lock lock(mMutex);
        mCaster = caster;
        mCasterOwner = owner ? owner->identity() : 0;
    }

    std::uint64_t Projectile::casterOwner() const
    {
        std::scoped_lock lock(mMutex);
        return mCasterOwner;
    }

    bool Projectile::acceptsOwner(std::uint64_t target) const
    {
        std::scoped_lock lock(mMutex);
        return target != mCasterOwner && (mValidTargets.empty()
            || std::ranges::find(mValidTargets, target) != mValidTargets.end());
    }

    void Projectile::setValidTargets(const std::vector<MWWorld::Ptr>& targets)
    {
        std::scoped_lock lock(mMutex);
        mValidTargets.clear();
        for (const auto& ptr : targets)
        {
            const auto* physicActor = mPhysics->getActor(ptr);
            if (physicActor)
                mValidTargets.push_back(physicActor->identity());
        }
    }


}
