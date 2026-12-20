#include <algorithm>
#include <memory>

#include <BulletCollision/CollisionShapes/btSphereShape.h>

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
        : PtrHolder(MWWorld::Ptr(), position)
        , mRadius(radius)
        , mHitWater(false)
        , mActive(true)
        , mHitTarget(nullptr)
        , mPhysics(physicssystem)
        , mTaskScheduler(scheduler)
    {
        mShape = std::make_unique<btSphereShape>(radius);
        mConvexShape = static_cast<btConvexShape*>(mShape.get());

        mCollisionObject = std::make_unique<btCollisionObject>();
        mCollisionObject->setCollisionFlags(btCollisionObject::CF_KINEMATIC_OBJECT);
        mCollisionObject->setActivationState(DISABLE_DEACTIVATION);
        mCollisionObject->setCollisionShape(mShape.get());
        mCollisionObject->setUserPointer(this);

        mPosition = position;
        mPreviousPosition = position;
        mSimulationPosition = position;
        setCaster(caster);

        const int collisionMask = CollisionType_World | CollisionType_HeightMap | CollisionType_Actor
            | CollisionType_Door | CollisionType_Water | CollisionType_Projectile;
        mTaskScheduler->addCollisionObject(mCollisionObject.get(), CollisionType_Projectile, collisionMask);

        updateCollisionObjectPosition();
    }

    Projectile::~Projectile()
    {
        if (!mActive)
            mPhysics->reportCollision(mHitPosition, mHitNormal);
        mTaskScheduler->removeCollisionObject(mCollisionObject.get());
    }

    void Projectile::updateCollisionObjectPosition()
    {
        std::scoped_lock lock(mMutex);
        auto& trans = mCollisionObject->getWorldTransform();
        trans.setOrigin(Misc::Convert::toBullet(mPosition));
        mQueryPosition = { static_cast<float>(mPosition.x()), static_cast<float>(mPosition.y()),
            static_cast<float>(mPosition.z()) };
        mCollisionObject->setWorldTransform(trans);
    }

    Physics::Point Projectile::queryPosition() const
    {
        std::scoped_lock lock(mMutex);
        return mQueryPosition;
    }

    void Projectile::hit(const btCollisionObject* target, btVector3 pos, btVector3 normal)
    {
        bool active = true;
        if (!mActive.compare_exchange_strong(active, false, std::memory_order_relaxed) || !active)
            return;
        mHitTarget = target;
        mHitPosition = pos;
        mHitNormal = normal;
    }

    void Projectile::hitPlacement(
        std::uint32_t placement, const osg::Vec3f& point, const osg::Vec3f& normal, bool water)
    {
        std::scoped_lock lock(mMutex);
        if (!mActive.load(std::memory_order_relaxed))
            return;
        mHitPlacement = placement;
        mHitWater = water;
        mHitPosition = Misc::Convert::toBullet(point);
        mHitNormal = Misc::Convert::toBullet(normal);
        mActive.store(false, std::memory_order_release);
    }

    MWWorld::Ptr Projectile::getTarget() const
    {
        assert(!mActive);
        if (mHitPlacement)
            return mPhysics->placementPtr(*mHitPlacement);
        auto* target = static_cast<PtrHolder*>(mHitTarget->getUserPointer());
        return target ? target->getPtr() : MWWorld::Ptr();
    }

    MWWorld::Ptr Projectile::getCaster() const
    {
        return mCaster;
    }

    void Projectile::setCaster(const MWWorld::Ptr& caster)
    {
        const PtrHolder* owner = mPhysics->getActor(caster);
        if (!owner)
            owner = mPhysics->getObject(caster);
        std::scoped_lock lock(mMutex);
        mCaster = caster;
        mCasterOwner = owner;
        mCasterColObj = owner ? owner->getCollisionObject() : nullptr;
    }

    const PtrHolder* Projectile::casterOwner() const
    {
        std::scoped_lock lock(mMutex);
        return mCasterOwner;
    }

    bool Projectile::acceptsOwner(const PtrHolder* target) const
    {
        std::scoped_lock lock(mMutex);
        return target != mCasterOwner && (mValidTargets.empty()
            || std::ranges::any_of(mValidTargets, [target](const auto& entry) { return target == entry.first; }));
    }

    void Projectile::setValidTargets(const std::vector<MWWorld::Ptr>& targets)
    {
        std::scoped_lock lock(mMutex);
        mValidTargets.clear();
        for (const auto& ptr : targets)
        {
            const auto* physicActor = mPhysics->getActor(ptr);
            if (physicActor)
                mValidTargets.emplace_back(physicActor, physicActor->getCollisionObject());
        }
    }

    bool Projectile::isValidTarget(const btCollisionObject* target) const
    {
        assert(target);
        std::scoped_lock lock(mMutex);
        if (mCasterColObj == target)
            return false;

        if (mValidTargets.empty())
            return true;

        return std::any_of(mValidTargets.begin(), mValidTargets.end(),
            [target](const auto& entry) { return target == entry.second; });
    }

}
