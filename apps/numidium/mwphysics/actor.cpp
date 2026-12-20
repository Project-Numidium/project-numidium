#include "actor.hpp"

#ifndef NUMIDIUM_JOLT_ONLY
#include <BulletCollision/CollisionShapes/btCylinderShape.h>
#endif

#include <components/debug/debuglog.hpp>
#include <components/misc/convert.hpp>
#ifdef NUMIDIUM_JOLT_ONLY
#include <components/resource/collisionshapeinstance.hpp>
#else
#include <components/resource/bulletshape.hpp>
#endif
#include <components/sceneutil/positionattitudetransform.hpp>

#include "../mwmechanics/creaturestats.hpp"
#include "../mwworld/class.hpp"

#include "collisiontype.hpp"
#include "mtphysics.hpp"
#ifndef NUMIDIUM_JOLT_ONLY
#include "trace.h"
#endif

#include <cmath>

namespace MWPhysics
{

    Actor::Actor(const MWWorld::Ptr& ptr, const ActorShape& shape, PhysicsTaskScheduler* scheduler,
        bool canWaterWalk, DetourNavigator::CollisionShapeType collisionShapeType)
        : CollisionOwner(ptr, ptr.getRefData().getPosition().asVec3())
        , mStandingOnPtr(nullptr)
        , mCanWaterWalk(canWaterWalk)
        , mWalkingOnWater(false)
        , mMeshTranslation(shape.mCollisionBox.mCenter)
        , mOriginalHalfExtents(shape.mCollisionBox.mExtents)
        , mStuckFrames(0)
        , mLastStuckPosition{ 0, 0, 0 }
        , mForce(0.f, 0.f, 0.f)
        , mOnGround(ptr.getClass().getCreatureStats(ptr).getFallHeight() == 0)
        , mOnSlope(false)
        , mInternalCollisionMode(true)
        , mExternalCollisionMode(true)
        , mActive(false)
        , mTaskScheduler(scheduler)
    {
        // We can not create actor without collisions - he will fall through the ground.
        // In this case we should autogenerate collision box based on mesh shape
        // (NPCs have bodyparts and use a different approach)
        if (!ptr.getClass().isNpc() && mOriginalHalfExtents.length2() == 0.f)
        {
#ifdef NUMIDIUM_JOLT_ONLY
            if (shape.hasCollision())
            {
                const auto bounds = Resource::CollisionShapeInstance::localBounds(shape);
                mOriginalHalfExtents = (bounds.corner(7) - bounds.corner(0)) * 0.5;
#else
            if (shape.mCollisionShape)
            {
                btTransform transform;
                transform.setIdentity();
                btVector3 min;
                btVector3 max;

                shape.mCollisionShape->getAabb(transform, min, max);
                mOriginalHalfExtents.x() = static_cast<float>((max[0] - min[0]) / 2.f);
                mOriginalHalfExtents.y() = static_cast<float>((max[1] - min[1]) / 2.f);
                mOriginalHalfExtents.z() = static_cast<float>((max[2] - min[2]) / 2.f);
#endif

                mMeshTranslation = osg::Vec3f(0.f, 0.f, mOriginalHalfExtents.z());
            }

            if (mOriginalHalfExtents.length2() == 0.f)
                Log(Debug::Error) << "Error: Failed to calculate bounding box for actor \""
                                  << ptr.getCellRef().getRefId() << "\".";
        }

#ifndef NUMIDIUM_JOLT_ONLY
        const btVector3 halfExtents = Misc::Convert::toBullet(mOriginalHalfExtents);
#endif
        float extRatio = 0.f;
        if (mOriginalHalfExtents.y() != 0.f)
            extRatio = mOriginalHalfExtents.x() / mOriginalHalfExtents.y();

        if (mMeshTranslation.x() == 0.0 && mMeshTranslation.y() == 0.0 && extRatio >= 1.f / 1.1f && extRatio <= 1.1f)
        {
            switch (collisionShapeType)
            {
                case DetourNavigator::CollisionShapeType::Aabb:
#ifndef NUMIDIUM_JOLT_ONLY
                    mShape = std::make_unique<btBoxShape>(halfExtents);
#endif
                    mRotationallyInvariant = true;
                    break;
                case DetourNavigator::CollisionShapeType::RotatingBox:
#ifndef NUMIDIUM_JOLT_ONLY
                    mShape = std::make_unique<btBoxShape>(halfExtents);
#endif
                    mRotationallyInvariant = false;
                    break;
                case DetourNavigator::CollisionShapeType::Cylinder:
#ifndef NUMIDIUM_JOLT_ONLY
                    mShape = std::make_unique<btCylinderShapeZ>(halfExtents);
#endif
                    mRotationallyInvariant = true;
                    break;
            }
            mCollisionShapeType = collisionShapeType;
        }
        else
        {
#ifndef NUMIDIUM_JOLT_ONLY
            mShape = std::make_unique<btBoxShape>(halfExtents);
#endif
            mRotationallyInvariant = false;
            mCollisionShapeType = DetourNavigator::CollisionShapeType::RotatingBox;
        }

#ifndef NUMIDIUM_JOLT_ONLY
        mConvexShape = static_cast<btConvexShape*>(mShape.get());
        mConvexShape->setMargin(0.001); // make sure bullet isn't using the huge default convex shape margin of 0.04

        mCollisionObject = std::make_unique<btCollisionObject>();
        mCollisionObject->setCollisionFlags(btCollisionObject::CF_KINEMATIC_OBJECT);
        mCollisionObject->setActivationState(DISABLE_DEACTIVATION);
        mCollisionObject->setCollisionShape(mShape.get());
        mCollisionObject->setUserPointer(this);
#endif

        updateScaleUnsafe();

        if (!mRotationallyInvariant)
        {
            const SceneUtil::PositionAttitudeTransform* baseNode = mPtr.getRefData().getBaseNode();
            if (baseNode)
                mRotation = baseNode->getAttitude();
        }

        // Registration precedes the first position update. The initial proxy is unscaled at the origin.
        mOccupancy.mHalf = mOriginalHalfExtents;
#ifndef NUMIDIUM_JOLT_ONLY
        addCollisionMask(getCollisionMask());
#endif
        updateCollisionObjectPositionUnsafe();
    }

    Actor::~Actor()
    {
#ifndef NUMIDIUM_JOLT_ONLY
        mTaskScheduler->removeCollisionObject(mCollisionObject.get());
#endif
    }

    void Actor::enableCollisionMode(bool collision)
    {
        mInternalCollisionMode = collision;
    }

    void Actor::enableCollisionBody(bool collision)
    {
        if (mExternalCollisionMode != collision)
        {
            mExternalCollisionMode = collision;
            updateCollisionMask();
        }
    }

#ifndef NUMIDIUM_JOLT_ONLY
    void Actor::addCollisionMask(int collisionMask)
    {
        mTaskScheduler->addCollisionObject(mCollisionObject.get(), CollisionType_Actor, collisionMask);
    }
#endif

    void Actor::updateCollisionMask()
    {
#ifndef NUMIDIUM_JOLT_ONLY
        mTaskScheduler->setCollisionFilterMask(mCollisionObject.get(), getCollisionMask());
#endif
    }

    int Actor::getCollisionMask() const
    {
        int collisionMask = CollisionType_World | CollisionType_HeightMap;
        if (mExternalCollisionMode)
            collisionMask |= CollisionType_Actor | CollisionType_Projectile | CollisionType_Door;
        if (mCanWaterWalk)
            collisionMask |= CollisionType_Water;
        return collisionMask;
    }

    void Actor::updatePosition()
    {
        std::scoped_lock lock(mPositionMutex);
        const auto worldPosition = mPtr.getRefData().getPosition().asVec3();
        mPreviousPosition = worldPosition;
        mPosition = worldPosition;
        mSimulationPosition = worldPosition;
        mPositionOffset = osg::Vec3f();
        mStandingOnPtr = nullptr;
        mSkipSimulation = true;
    }

    void Actor::setSimulationPosition(const osg::Vec3f& position)
    {
        if (!std::exchange(mSkipSimulation, false))
            mSimulationPosition = position;
    }

    osg::Vec3f Actor::getScaledMeshTranslation() const
    {
        return mRotation * osg::componentMultiply(mMeshTranslation, mScale);
    }

    void Actor::updateCollisionObjectPosition()
    {
        std::scoped_lock lock(mPositionMutex);
        updateCollisionObjectPositionUnsafe();
        const auto& p = mQueryPose.mPosition;
        const auto half = osg::componentMultiply(osg::Vec3d(mOriginalHalfExtents), osg::Vec3d(mScale));
        mOccupancy.update({ p.mX, p.mY, p.mZ }, mRotation, half);
    }

    bool Actor::occupies(const osg::Vec3f& point, float radius) const
    {
        std::scoped_lock lock(mPositionMutex);
        return mOccupancy.intersects(point, radius);
    }

    void Actor::updateCollisionObjectPositionUnsafe()
    {
#ifndef NUMIDIUM_JOLT_ONLY
        mShape->setLocalScaling(Misc::Convert::toBullet(mScale));
#endif
        osg::Vec3f newPosition = getScaledMeshTranslation() + mPosition;

#ifndef NUMIDIUM_JOLT_ONLY
        auto& trans = mCollisionObject->getWorldTransform();
        trans.setOrigin(Misc::Convert::toBullet(newPosition));
        trans.setRotation(Misc::Convert::toBullet(mRotation));
#endif
        // Publish the same simulation pose as the broadphase, never the interpolated render pose.
        mQueryPose = { { newPosition.x(), newPosition.y(), newPosition.z() },
            { static_cast<float>(mRotation.x()), static_cast<float>(mRotation.y()),
                static_cast<float>(mRotation.z()), static_cast<float>(mRotation.w()) } };
        mQueryHalfExtents = { mHalfExtents.x(), mHalfExtents.y(), mHalfExtents.z() };
#ifndef NUMIDIUM_JOLT_ONLY
        mCollisionObject->setWorldTransform(trans);
#endif
    }

    std::pair<Physics::Transform, Physics::Point> Actor::queryState() const
    {
        std::scoped_lock lock(mPositionMutex);
        return { mQueryPose, mQueryHalfExtents };
    }

    osg::Vec3f Actor::getCollisionObjectPosition() const
    {
        std::scoped_lock lock(mPositionMutex);
        return getScaledMeshTranslation() + mPosition;
    }

    bool Actor::setPosition(const osg::Vec3f& position)
    {
        std::scoped_lock lock(mPositionMutex);
        const bool worldPositionChanged = mPositionOffset.length2() != 0;
        applyOffsetChange();
        if (worldPositionChanged || mSkipSimulation)
            return true;
        mPreviousPosition = mPosition;
        mPosition = position;
        return mPreviousPosition != mPosition;
    }

    void Actor::adjustPosition(const osg::Vec3f& offset)
    {
        std::scoped_lock lock(mPositionMutex);
        mPositionOffset += offset;
    }

    osg::Vec3f Actor::applyOffsetChange()
    {
        if (mPositionOffset.length2() != 0)
        {
            mPosition += mPositionOffset;
            mPreviousPosition += mPositionOffset;
            mSimulationPosition += mPositionOffset;
            mPositionOffset = osg::Vec3f();
        }
        return mPosition;
    }

    void Actor::setRotation(osg::Quat quat)
    {
        std::scoped_lock lock(mPositionMutex);
        mRotation = quat;
    }

    bool Actor::isRotationallyInvariant() const
    {
        return mRotationallyInvariant;
    }

    void Actor::updateScale()
    {
        std::scoped_lock lock(mPositionMutex);
        updateScaleUnsafe();
    }

    void Actor::updateScaleUnsafe()
    {
        float scale = mPtr.getCellRef().getScale();
        osg::Vec3f scaleVec(scale, scale, scale);

        mPtr.getClass().adjustScale(mPtr, scaleVec, false);
        mScale = scaleVec;
        mHalfExtents = osg::componentMultiply(mOriginalHalfExtents, scaleVec);

        scaleVec = osg::Vec3f(scale, scale, scale);
        mPtr.getClass().adjustScale(mPtr, scaleVec, true);
        mRenderingHalfExtents = osg::componentMultiply(mOriginalHalfExtents, scaleVec);
    }

    osg::Vec3f Actor::getHalfExtents() const
    {
        return mHalfExtents;
    }

    osg::Vec3f Actor::getOriginalHalfExtents() const
    {
        return mOriginalHalfExtents;
    }

    osg::Vec3f Actor::getRenderingHalfExtents() const
    {
        return mRenderingHalfExtents;
    }

    void Actor::setInertialForce(const osg::Vec3f& force)
    {
        mForce = force;
    }

    void Actor::setOnGround(bool grounded)
    {
        mOnGround = grounded;
    }

    void Actor::setOnSlope(bool slope)
    {
        mOnSlope = slope;
    }

    bool Actor::isWalkingOnWater() const
    {
        return mWalkingOnWater;
    }

    void Actor::setWalkingOnWater(bool walkingOnWater)
    {
        mWalkingOnWater = walkingOnWater;
    }

    void Actor::setCanWaterWalk(bool waterWalk)
    {
        if (waterWalk != mCanWaterWalk)
        {
            mCanWaterWalk = waterWalk;
            updateCollisionMask();
        }
    }

    MWWorld::Ptr Actor::getStandingOnPtr() const
    {
        std::scoped_lock lock(mPositionMutex);
        return mStandingOnPtr;
    }

    void Actor::setStandingOnPtr(const MWWorld::Ptr& ptr)
    {
        std::scoped_lock lock(mPositionMutex);
        mStandingOnPtr = ptr;
    }

#ifndef NUMIDIUM_JOLT_ONLY
    bool Actor::canMoveToWaterSurface(float waterlevel, const btCollisionWorld* world) const
    {
        const float halfZ = getHalfExtents().z();
        const osg::Vec3f actorPosition = getPosition();
        const osg::Vec3f startingPosition(actorPosition.x(), actorPosition.y(), actorPosition.z() + halfZ);
        const osg::Vec3f destinationPosition(actorPosition.x(), actorPosition.y(), waterlevel + halfZ);
        MWPhysics::ActorTracer tracer;
        tracer.doTrace(getCollisionObject(), startingPosition, destinationPosition, world);
        return (tracer.mFraction >= 1.0f);
    }
#endif

}
