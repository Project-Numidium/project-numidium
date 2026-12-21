#include "movementsolver.hpp"

#include <components/esm3/loadgmst.hpp>
#include <components/misc/convert.hpp>
#include <components/physics/character.hpp>

#include "../mwbase/environment.hpp"

#include "../mwworld/esmstore.hpp"

#include "actor.hpp"
#include "collisiontype.hpp"
#include "constants.hpp"
#include "object.hpp"
#include "physicssystem.hpp"
#include "projectile.hpp"
#include "workerqueries.hpp"

#include <boost/container/small_vector.hpp>

#include <algorithm>
#include <cmath>

namespace MWPhysics
{

    namespace
    {
        Physics::CharacterHit traceActor(const WorkerQueries<PtrHolder>& step, const PtrHolder& actor,
            const osg::Vec3f& from, const osg::Vec3f& to, bool shortTrace = false, bool ground = false)
        {
            return step.trace(actor, from, to, shortTrace, ground,
                [&](const PtrHolder& owner, const osg::Vec3f& p, const osg::Vec3f& n) {
                    auto& projectile = static_cast<Projectile&>(const_cast<PtrHolder&>(owner));
                    if (projectile.isActive() && projectile.acceptsOwner(actor.identity()))
                        projectile.hitPlacement(step.placement(actor), p, n);
                });
        }

        class ActorWorld final : public Physics::CharacterWorld
        {
        public:
            explicit ActorWorld(const ActorFrameData& actor)
                : mActor(actor)
            {
            }

            Physics::CharacterHit sweep(const osg::Vec3f& from, const osg::Vec3f& to, bool shortTrace) const override
            {
                return traceActor(*mActor.mStep, *mActor.mOwner, from, to, shortTrace);
            }

            void contact(const Physics::CharacterHit& hit) const override
            {
                auto* holder = const_cast<PtrHolder*>(mActor.mStep->owner(hit.mObject));
                if (auto* object = dynamic_cast<Object*>(holder))
                    object->addCollision(mActor.mIsPlayer ? ScriptedCollisionType_Player : ScriptedCollisionType_Actor);
            }

        private:
            const ActorFrameData& mActor;
        };

        class ContactCollectionCallback
        {
        public:
            explicit ContactCollectionCallback(const osg::Vec3f& velocity)
                : mVelocity(velocity)
            {
            }

            double accumulate(const osg::Vec3d& normal, double distance)
            {
                // ignore overlap if we're moving in the same direction as it would push us out (don't change this to
                // >=, that would break detection when not moving)
                if (normal * mVelocity > 0.0)
                    return 0.0;
                auto delta = normal * -distance;
                mContactSum += delta;
                mMaxX = std::max(std::abs(delta.x()), mMaxX);
                mMaxY = std::max(std::abs(delta.y()), mMaxY);
                mMaxZ = std::max(std::abs(delta.z()), mMaxZ);
                if (distance < mDistance)
                {
                    mDistance = distance;
                    mNormal = normal;
                    mDelta = delta;
                    return mDistance;
                }
                else
                {
                    return 0.0;
                }
            }

            double mMaxX = 0.0;
            double mMaxY = 0.0;
            double mMaxZ = 0.0;
            osg::Vec3d mContactSum{ 0.0, 0.0, 0.0 };
            osg::Vec3d mNormal{ 0.0, 0.0, 0.0 }; // points towards "me"
            osg::Vec3d mDelta{ 0.0, 0.0, 0.0 }; // points towards "me"
            double mDistance = 0.0; // negative or zero

        protected:
            osg::Vec3d mVelocity;
        };
    }

    bool MovementSolver::canReachWater(const Actor& actor, float level, const WorkerQueries<PtrHolder>& step)
    {
        const float half = actor.getHalfExtents().z();
        const osg::Vec3f p = actor.getPosition();
        return traceActor(step, actor, { p.x(), p.y(), p.z() + half }, { p.x(), p.y(), level + half }).mFraction >= 1;
    }

    osg::Vec3f MovementSolver::traceDown(const MWWorld::Ptr& ptr, const osg::Vec3f& position, Actor* actor,
        float maxHeight, const WorkerQueries<PtrHolder>* step)
    {
        osg::Vec3f offset = actor->getCollisionObjectPosition() - ptr.getRefData().getPosition().asVec3();

        const auto from = position + offset;
        const auto to = from - osg::Vec3f(0, 0, maxHeight);
        Physics::CharacterHit tracer;
        if (step)
            tracer = traceActor(*step, *actor, from, to, false, true);
        if (tracer.mFraction >= 1.0f)
        {
            actor->setOnGround(false);
            return position;
        }
        actor->setOnGround(true);

        // Verify broken door destinations with the original feet ray and layer mask.
        bool hit = false;
        osg::Vec3f point, normal;
        if (step)
        {
            if (const auto ray = step->groundRay({ position.x(), position.y(), position.z() },
                    { position.x(), position.y(), position.z() - maxHeight }))
            {
                point.set(ray->mPosition.mX, ray->mPosition.mY, ray->mPosition.mZ);
                normal.set(ray->mNormal.mX, ray->mNormal.mY, ray->mNormal.mZ);
                hit = true;
            }
        }
        if (hit && ((point - tracer.mEndPos + offset).length2() > 35 * 35 || !isWalkableSlope(tracer.mPlaneNormal)))
        {
            actor->setOnSlope(!isWalkableSlope(normal));
            return point + osg::Vec3f(0.f, 0.f, sGroundOffset);
        }

        actor->setOnSlope(!isWalkableSlope(tracer.mPlaneNormal));

        return tracer.mEndPos - offset + osg::Vec3f(0.f, 0.f, sGroundOffset);
    }

    void MovementSolver::move(
        ActorFrameData& actor, float time, const WorldFrameData& worldData)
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

        const ActorWorld world(actor);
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
            .mStandingOn = actor.mStandingPlacement };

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
        actor.mStandingPlacement = motion.mStandingOn;
        actor.mIsOnGround = motion.mIsOnGround;
        actor.mIsOnSlope = motion.mIsOnSlope;
        actor.mWalkingOnWater = motion.mWalkingOnWater;
    }

    void MovementSolver::move(ProjectileFrameData& projectile, float time)
    {
        const auto* step = projectile.mStep;
        {
            auto& source = *projectile.mProjectile;
            const auto end = projectile.mPosition + projectile.mMovement * time;
            const auto hit = step->projectileIf(source,
                [caster = source.casterOwner()](const PtrHolder& owner) { return owner.identity() != caster; },
                projectile.mPosition, end);
            // The native callback selects the closest non-caster before checking target eligibility.
            if (hit)
            {
                bool valid = true;
                if (hit->mGroup == CollisionType_Actor)
                    valid = source.acceptsOwner(hit->mOwner->identity());
                else if (hit->mGroup == CollisionType_Projectile)
                {
                    auto& other = static_cast<Projectile&>(const_cast<PtrHolder&>(*hit->mOwner));
                    valid = source.acceptsOwner(other.casterOwner());
                    if (valid)
                        other.hitPlacement(step->placement(source), hit->mPoint, hit->mNormal);
                }
                if (valid)
                    source.hitPlacement(hit->mPlacement, hit->mPoint, hit->mNormal, hit->mGroup == CollisionType_Water);
            }
            projectile.mPosition = hit && !source.isActive() ? hit->mPoint : end;
            return;
        }

    }

    osg::Vec3d addMarginToDelta(osg::Vec3d delta)
    {
        if (delta.length2() == 0.0)
            return delta;
        return delta + delta * (sCollisionMargin / delta.length());
    }

    void MovementSolver::unstuck(ActorFrameData& actor)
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

        auto gatherContacts = [&](osg::Vec3d newOffset) -> ContactCollectionCallback {
            goodPosition = refPosition + addMarginToDelta(newOffset);
            {
                ContactCollectionCallback callback(velocity);
                actor.mStep->penetration(*actor.mOwner, goodPosition, [&](const osg::Vec3f& normal, float depth) {
                    callback.accumulate(normal, -depth);
                });
                return callback;
            }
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

        actor.mPosition = tempPosition;
    }
}
