#include <algorithm>
#include <memory>

#ifndef NUMIDIUM_JOLT_ONLY
#include <BulletCollision/CollisionShapes/btSphereShape.h>
#endif

#include <components/misc/convert.hpp>

#include "actor.hpp"
#include "collisiontype.hpp"
#include "mtphysics.hpp"
#include "object.hpp"
#include "projectile.hpp"

namespace MWPhysics
{
    Projectile::Projectile(const MWWorld::Ptr& caster, const osg::Vec3f& position, float radius,
        PhysicsTaskScheduler* scheduler, PhysicsSystem* physicssystem)
        : CollisionOwner(MWWorld::Ptr(), position)
        , mRadius(radius)
        , mHitWater(false)
        , mActive(true)
#ifndef NUMIDIUM_JOLT_ONLY
        , mHitTarget(nullptr)
#endif
        , mPhysics(physicssystem)
        , mTaskScheduler(scheduler)
    {
#ifndef NUMIDIUM_JOLT_ONLY
        mShape = std::make_unique<btSphereShape>(radius);
        mConvexShape = static_cast<btConvexShape*>(mShape.get());

        mCollisionObject = std::make_unique<btCollisionObject>();
        mCollisionObject->setCollisionFlags(btCollisionObject::CF_KINEMATIC_OBJECT);
        mCollisionObject->setActivationState(DISABLE_DEACTIVATION);
        mCollisionObject->setCollisionShape(mShape.get());
        mCollisionObject->setUserPointer(this);
#endif

        mPosition = position;
        mPreviousPosition = position;
        mSimulationPosition = position;
        setCaster(caster);

#ifndef NUMIDIUM_JOLT_ONLY
        const int collisionMask = CollisionType_World | CollisionType_HeightMap | CollisionType_Actor
            | CollisionType_Door | CollisionType_Water | CollisionType_Projectile;
        mTaskScheduler->addCollisionObject(mCollisionObject.get(), CollisionType_Projectile, collisionMask);
#endif

        updateCollisionObjectPosition();
    }

    Projectile::~Projectile()
    {
        if (!mActive)
            mPhysics->reportCollision(mHitPosition, mHitNormal);
#ifndef NUMIDIUM_JOLT_ONLY
        mTaskScheduler->removeCollisionObject(mCollisionObject.get());
#endif
    }

    void Projectile::updateCollisionObjectPosition()
    {
        std::scoped_lock lock(mMutex);
#ifndef NUMIDIUM_JOLT_ONLY
        auto& trans = mCollisionObject->getWorldTransform();
        trans.setOrigin(Misc::Convert::toBullet(mPosition));
#endif
        mQueryPosition = { static_cast<float>(mPosition.x()), static_cast<float>(mPosition.y()),
            static_cast<float>(mPosition.z()) };
#ifndef NUMIDIUM_JOLT_ONLY
        mCollisionObject->setWorldTransform(trans);
#endif
    }

    Physics::Point Projectile::queryPosition() const
    {
        std::scoped_lock lock(mMutex);
        return mQueryPosition;
    }

#ifndef NUMIDIUM_JOLT_ONLY
    void Projectile::hit(const btCollisionObject* target, btVector3 pos, btVector3 normal)
    {
        bool active = true;
        if (!mActive.compare_exchange_strong(active, false, std::memory_order_relaxed) || !active)
            return;
        mHitTarget = target;
        mHitPosition = Misc::Convert::toOsg(pos);
        mHitNormal = Misc::Convert::toOsg(normal);
    }
#endif

    void Projectile::hitPlacement(
        std::uint32_t placement, const osg::Vec3f& point, const osg::Vec3f& normal, bool water)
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
#ifdef NUMIDIUM_JOLT_ONLY
        throw std::logic_error("Projectile impact missing its placement");
#else
        auto* target = static_cast<PtrHolder*>(mHitTarget->getUserPointer());
        return target ? target->getPtr() : MWWorld::Ptr();
#endif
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
#ifndef NUMIDIUM_JOLT_ONLY
        mCasterColObj = owner ? owner->getCollisionObject() : nullptr;
#endif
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

#ifndef NUMIDIUM_JOLT_ONLY
    bool Projectile::isValidTarget(const btCollisionObject* target) const
    {
        assert(target);
        const auto* owner = static_cast<const PtrHolder*>(target->getUserPointer());
        std::scoped_lock lock(mMutex);
        return target != mCasterColObj && (mValidTargets.empty()
            || (owner && std::ranges::find(mValidTargets, owner->identity()) != mValidTargets.end()));
    }
#endif

}
