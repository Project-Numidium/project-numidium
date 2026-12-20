#include "movementsolver.hpp"

#include <BulletCollision/CollisionDispatch/btCollisionObject.h>
#include <BulletCollision/CollisionDispatch/btCollisionWorld.h>
#include <BulletCollision/CollisionShapes/btConvexShape.h>

#include <components/esm3/loadgmst.hpp>
#include <components/misc/convert.hpp>
#include <components/physics/character.hpp>

#include "../mwbase/environment.hpp"

#include "../mwworld/esmstore.hpp"

#include "actor.hpp"
#include "collisiontype.hpp"
#include "constants.hpp"
#include "contacttestwrapper.h"
#include "object.hpp"
#include "physicssystem.hpp"
#include "projectile.hpp"
#include "projectileconvexcallback.hpp"
#include "trace.h"

#include <boost/container/small_vector.hpp>

#include <algorithm>
#include <cmath>

namespace MWPhysics
{
    static bool isActor(const btCollisionObject* obj)
    {
        assert(obj);
        return obj->getBroadphaseHandle()->m_collisionFilterGroup == CollisionType_Actor;
    }

    namespace
    {
        class ActorWorld final : public Physics::CharacterWorld
        {
        public:
            ActorWorld(const ActorFrameData& actor, const btCollisionWorld* world)
                : mActor(actor)
                , mWorld(world)
            {
            }

            // The scheduler holds the native bodies for this move. Resolve handles before leaving that scope.
            Physics::BodyHandle handle(const btCollisionObject* body) const
            {
                if (!body)
                    return {};
                auto it = std::find(mBodies.begin(), mBodies.end(), body);
                const auto index = static_cast<std::uint32_t>(it - mBodies.begin());
                if (it == mBodies.end())
                    mBodies.push_back(body);
                return { index, mGeneration };
            }

            const btCollisionObject* resolve(Physics::BodyHandle body) const
            {
                if (!body)
                    return nullptr;
                if (body.mGeneration != mGeneration || body.mIndex >= mBodies.size())
                    throw std::logic_error("Character hit outside the current move");
                return mBodies[body.mIndex];
            }

            Physics::CharacterHit sweep(const osg::Vec3f& from, const osg::Vec3f& to, bool shortTrace) const override
            {
                ActorTracer hit;
                hit.doTrace(mActor.mCollisionObject, from, to, mWorld, shortTrace);
                const auto* object = hit.mHitObject;
                return { hit.mEndPos, hit.mPlaneNormal, hit.mHitPoint, hit.mFraction, object && isActor(object),
                    object && object->getBroadphaseHandle()->m_collisionFilterGroup == CollisionType_Water, handle(object) };
            }

            void contact(const Physics::CharacterHit& hit) const override
            {
                auto* holder = static_cast<PtrHolder*>(resolve(hit.mObject)->getUserPointer());
                if (auto* object = dynamic_cast<Object*>(holder))
                    object->addCollision(mActor.mIsPlayer ? ScriptedCollisionType_Player : ScriptedCollisionType_Actor);
            }

        private:
            const ActorFrameData& mActor;
            const btCollisionWorld* mWorld;
            const std::uint64_t mGeneration = Physics::allocateBodyGeneration();
            mutable boost::container::small_vector<const btCollisionObject*, 8> mBodies;
        };

        class ContactCollectionCallback : public btCollisionWorld::ContactResultCallback
        {
        public:
            explicit ContactCollectionCallback(const btCollisionObject& me, const osg::Vec3f& velocity)
                : mVelocity(Misc::Convert::toBullet(velocity))
            {
                m_collisionFilterGroup = me.getBroadphaseHandle()->m_collisionFilterGroup;
                m_collisionFilterMask = me.getBroadphaseHandle()->m_collisionFilterMask & ~CollisionType_Projectile;
            }

            btScalar addSingleResult(btManifoldPoint& contact, const btCollisionObjectWrapper* colObj0Wrap,
                int /*partId0*/, int /*index0*/, const btCollisionObjectWrapper* colObj1Wrap, int /*partId1*/,
                int /*index1*/) override
            {
                if (isActor(colObj0Wrap->getCollisionObject()) && isActor(colObj1Wrap->getCollisionObject()))
                    return 0.0;
                // ignore overlap if we're moving in the same direction as it would push us out (don't change this to
                // >=, that would break detection when not moving)
                if (contact.m_normalWorldOnB.dot(mVelocity) > 0.0)
                    return 0.0;
                auto delta = contact.m_normalWorldOnB * -contact.m_distance1;
                mContactSum += delta;
                mMaxX = std::max(std::abs(delta.x()), mMaxX);
                mMaxY = std::max(std::abs(delta.y()), mMaxY);
                mMaxZ = std::max(std::abs(delta.z()), mMaxZ);
                if (contact.m_distance1 < mDistance)
                {
                    mDistance = contact.m_distance1;
                    mNormal = contact.m_normalWorldOnB;
                    mDelta = delta;
                    return mDistance;
                }
                else
                {
                    return 0.0;
                }
            }

            btScalar mMaxX = 0.0;
            btScalar mMaxY = 0.0;
            btScalar mMaxZ = 0.0;
            btVector3 mContactSum{ 0.0, 0.0, 0.0 };
            btVector3 mNormal{ 0.0, 0.0, 0.0 }; // points towards "me"
            btVector3 mDelta{ 0.0, 0.0, 0.0 }; // points towards "me"
            btScalar mDistance = 0.0; // negative or zero

        protected:
            btVector3 mVelocity;
        };
    }

    osg::Vec3f MovementSolver::traceDown(const MWWorld::Ptr& ptr, const osg::Vec3f& position, Actor* actor,
        btCollisionWorld* collisionWorld, float maxHeight)
    {
        osg::Vec3f offset = actor->getCollisionObjectPosition() - ptr.getRefData().getPosition().asVec3();

        ActorTracer tracer;
        tracer.findGround(actor, position + offset, position + offset - osg::Vec3f(0, 0, maxHeight), collisionWorld);
        if (tracer.mFraction >= 1.0f)
        {
            actor->setOnGround(false);
            return position;
        }

        actor->setOnGround(true);

        // Check if we actually found a valid spawn point (use an infinitely thin ray this time).
        // Required for some broken door destinations in Morrowind.esm, where the spawn point
        // intersects with other geometry if the actor's base is taken into account
        btVector3 from = Misc::Convert::toBullet(position);
        btVector3 to = from - btVector3(0, 0, maxHeight);

        btCollisionWorld::ClosestRayResultCallback resultCallback1(from, to);
        resultCallback1.m_collisionFilterGroup = CollisionType_AnyPhysical;
        resultCallback1.m_collisionFilterMask = CollisionType_World | CollisionType_HeightMap;

        collisionWorld->rayTest(from, to, resultCallback1);

        if (resultCallback1.hasHit()
            && ((Misc::Convert::toOsg(resultCallback1.m_hitPointWorld) - tracer.mEndPos + offset).length2() > 35 * 35
                || !isWalkableSlope(tracer.mPlaneNormal)))
        {
            actor->setOnSlope(!isWalkableSlope(resultCallback1.m_hitNormalWorld));
            return Misc::Convert::toOsg(resultCallback1.m_hitPointWorld) + osg::Vec3f(0.f, 0.f, sGroundOffset);
        }

        actor->setOnSlope(!isWalkableSlope(tracer.mPlaneNormal));

        return tracer.mEndPos - offset + osg::Vec3f(0.f, 0.f, sGroundOffset);
    }

    void MovementSolver::move(
        ActorFrameData& actor, float time, const btCollisionWorld* collisionWorld, const WorldFrameData& worldData)
    {
        // Reset per-frame data
        actor.mWalkingOnWater = false;
        // Anything to collide with?
        if (actor.mSkipCollisionDetection)
        {
            actor.mPosition += (osg::Quat(actor.mRotation.x(), osg::Vec3f(-1, 0, 0))
                                   * osg::Quat(actor.mRotation.y(), osg::Vec3f(0, 0, -1)))
                * actor.mMovement * time;
            return;
        }

        Physics::CharacterSettings settings;
        settings.mHeight = 2 * actor.mHalfExtentsZ;
        settings.mExtraSteps = true;

        const ActorWorld world(actor, collisionWorld);
        Physics::CharacterMotion motion{ .mPosition = actor.mPosition,
            .mInertia = actor.mInertia,
            .mIsOnGround = actor.mIsOnGround,
            .mIsOnSlope = actor.mIsOnSlope,
            .mFlying = actor.mFlying,
            .mSwimLevel = actor.mSwimLevel,
            .mSlowFall = actor.mSlowFall,
            .mIsAquatic = actor.mIsAquatic,
            .mWaterlevel = actor.mWaterlevel,
            .mStuck = actor.mStuckFrames > 0,
            .mStandingOn = world.handle(actor.mStandingOn) };

        // Inert actors can be instructed to float to the surface.
        const bool floating = actor.mMovement.z() > 0 && actor.mInert && actor.mPosition.z() < actor.mSwimLevel;
        auto velocity = floating
            ? osg::Vec3f(0, 0, 25)
            : Physics::characterVelocity(motion, actor.mMovement, actor.mRotation.y(), actor.mRotation.x());

        // Now that we have the effective movement vector, apply wind forces to it
        if (worldData.mIsInStorm && velocity.length() > 0)
        {
            const MWWorld::ESMStore& store = *MWBase::Environment::get().getESMStore();
            const float fStromWalkMult = store.get<ESM::GameSetting>().find("fStromWalkMult")->mValue.getFloat();
            const float angleCos = worldData.mStormDirection * velocity / velocity.length();
            velocity *= 1.f + fStromWalkMult * angleCos;
        }

        Physics::moveCharacter(world, settings, motion, velocity, time);
        actor.mPosition = motion.mPosition;
        actor.mInertia = motion.mInertia;
        actor.mStandingOn = world.resolve(motion.mStandingOn);
        actor.mIsOnGround = motion.mIsOnGround;
        actor.mIsOnSlope = motion.mIsOnSlope;
        actor.mWalkingOnWater = motion.mWalkingOnWater;
    }

    void MovementSolver::move(ProjectileFrameData& projectile, float time, const btCollisionWorld* collisionWorld)
    {
        btVector3 btFrom = Misc::Convert::toBullet(projectile.mPosition);
        btVector3 btTo = Misc::Convert::toBullet(projectile.mPosition + projectile.mMovement * time);

        if (btFrom == btTo)
            return;

        assert(projectile.mProjectile != nullptr);

        ProjectileConvexCallback resultCallback(
            projectile.mCaster, projectile.mCollisionObject, btFrom, btTo, *projectile.mProjectile);
        resultCallback.m_collisionFilterMask = CollisionType_AnyPhysical;
        resultCallback.m_collisionFilterGroup = CollisionType_Projectile;

        const btQuaternion btrot = btQuaternion::getIdentity();

        const btCollisionShape* shape = projectile.mCollisionObject->getCollisionShape();
        assert(shape->isConvex());
        collisionWorld->convexSweepTest(static_cast<const btConvexShape*>(shape), btTransform(btrot, btFrom),
            btTransform(btrot, btTo), resultCallback);

        projectile.mPosition
            = Misc::Convert::toOsg(projectile.mProjectile->isActive() ? btTo : resultCallback.m_hitPointWorld);
    }

    btVector3 addMarginToDelta(btVector3 delta)
    {
        if (delta.length2() == 0.0)
            return delta;
        return delta + delta.normalized() * sCollisionMargin;
    }

    void MovementSolver::unstuck(ActorFrameData& actor, const btCollisionWorld* collisionWorld)
    {
        if (actor.mSkipCollisionDetection) // noclipping/tcl
            return;

        if (actor.mMovement.length2() == 0) // no AI nor player attempted to move, current position is assumed correct
            return;

        auto tempPosition = actor.mPosition;

        if (actor.mStuckFrames >= 10)
        {
            if ((actor.mLastStuckPosition - actor.mPosition).length2() < 100)
                return;
            else
            {
                actor.mStuckFrames = 0;
                actor.mLastStuckPosition = { 0, 0, 0 };
            }
        }

        // use vanilla-accurate collision hull position hack (do same hitbox offset hack as movement solver)
        // if vanilla compatibility didn't matter, the "correct" collision hull position would be
        // physicActor->getScaledMeshTranslation()
        const auto verticalHalfExtent = osg::Vec3f(0.0, 0.0, actor.mHalfExtentsZ);

        // use a 3d approximation of the movement vector to better judge player intent
        auto velocity = (osg::Quat(actor.mRotation.x(), osg::Vec3f(-1, 0, 0))
                            * osg::Quat(actor.mRotation.y(), osg::Vec3f(0, 0, -1)))
            * actor.mMovement;
        // try to pop outside of the world before doing anything else if we're inside of it
        if (!actor.mIsOnGround || actor.mIsOnSlope)
            velocity += actor.mInertia;

        // because of the internal collision box offset hack, and the fact that we're moving the collision box manually,
        // we need to replicate part of the collision box's transform process from scratch
        osg::Vec3f refPosition = tempPosition + verticalHalfExtent;
        osg::Vec3f goodPosition = refPosition;
        const btTransform oldTransform = actor.mCollisionObject->getWorldTransform();
        btTransform newTransform = oldTransform;

        auto gatherContacts = [&](btVector3 newOffset) -> ContactCollectionCallback {
            goodPosition = refPosition + Misc::Convert::toOsg(addMarginToDelta(newOffset));
            newTransform.setOrigin(Misc::Convert::toBullet(goodPosition));
            actor.mCollisionObject->setWorldTransform(newTransform);

            ContactCollectionCallback callback(*actor.mCollisionObject, velocity);
            ContactTestWrapper::contactTest(
                const_cast<btCollisionWorld*>(collisionWorld), actor.mCollisionObject, callback);
            return callback;
        };

        // check whether we're inside the world with our collision box with manually-derived offset
        auto contactCallback = gatherContacts({ 0.0, 0.0, 0.0 });
        if (contactCallback.mDistance < -sAllowedPenetration)
        {
            ++actor.mStuckFrames;
            actor.mLastStuckPosition = actor.mPosition;
            // we are; try moving it out of the world
            auto positionDelta = contactCallback.mContactSum;
            // limit rejection delta to the largest known individual rejections
            if (std::abs(positionDelta.x()) > contactCallback.mMaxX)
                positionDelta *= contactCallback.mMaxX / std::abs(positionDelta.x());
            if (std::abs(positionDelta.y()) > contactCallback.mMaxY)
                positionDelta *= contactCallback.mMaxY / std::abs(positionDelta.y());
            if (std::abs(positionDelta.z()) > contactCallback.mMaxZ)
                positionDelta *= contactCallback.mMaxZ / std::abs(positionDelta.z());

            auto contactCallback2 = gatherContacts(positionDelta);
            // successfully moved further out from contact (does not have to be in open space, just less inside of
            // things)
            if (contactCallback2.mDistance > contactCallback.mDistance)
                tempPosition = goodPosition - verticalHalfExtent;
            // try again but only upwards (fixes some bad coc floors)
            else
            {
                // upwards-only offset
                auto contactCallback3 = gatherContacts({ 0.0, 0.0, std::abs(positionDelta.z()) });
                // success
                if (contactCallback3.mDistance > contactCallback.mDistance)
                    tempPosition = goodPosition - verticalHalfExtent;
                else
                // try again but fixed distance up
                {
                    auto contactCallback4 = gatherContacts({ 0.0, 0.0, 10.0 });
                    // success
                    if (contactCallback4.mDistance > contactCallback.mDistance)
                        tempPosition = goodPosition - verticalHalfExtent;
                }
            }
        }
        else
        {
            actor.mStuckFrames = 0;
            actor.mLastStuckPosition = { 0, 0, 0 };
        }

        actor.mCollisionObject->setWorldTransform(oldTransform);
        actor.mPosition = tempPosition;
    }
}
