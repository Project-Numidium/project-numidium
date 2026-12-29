#include "movementsolver.hpp"
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>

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
            const Misc::Vec3f& from, const Misc::Vec3f& to, bool shortTrace = false, bool ground = false)
        {
            return step.trace(actor, from, to, shortTrace, ground,
                [&](const PtrHolder& owner, const Misc::Vec3f& p, const Misc::Vec3f& n) {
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

            Physics::CharacterHit sweep(const Misc::Vec3f& from, const Misc::Vec3f& to, bool shortTrace) const override
            {
                return traceActor(*mActor.mStep, *mActor.mOwner, from, to, shortTrace);
            }

            void penetrations(const Misc::Vec3f& center, const Physics::PenetrationSink& emit) const override
            {
                mActor.mStep->penetration(*mActor.mOwner, center, [&](const Misc::Vec3f& n, float depth) {
                    emit({ n.x(), n.y(), n.z() }, depth);
                });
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

    }

    bool MovementSolver::canReachWater(const Actor& actor, float level, const WorkerQueries<PtrHolder>& step)
    {
        const float half = actor.getHalfExtents().z();
        const Misc::Vec3f p = actor.getPosition();
        return traceActor(step, actor, { p.x(), p.y(), p.z() + half }, { p.x(), p.y(), level + half }).mFraction >= 1;
    }

    Misc::Vec3f MovementSolver::traceDown(const MWWorld::Ptr& ptr, const Misc::Vec3f& position, Actor* actor,
        float maxHeight, const WorkerQueries<PtrHolder>* step)
    {
        Misc::Vec3f offset = actor->getCollisionObjectPosition() - ptr.getRefData().getPosition().asVec3();

        const auto from = position + offset;
        const auto to = from - Misc::Vec3f(0, 0, maxHeight);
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
        Misc::Vec3f point, normal;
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
            return point + Misc::Vec3f(0.f, 0.f, sGroundOffset);
        }

        actor->setOnSlope(!isWalkableSlope(tracer.mPlaneNormal));

        return tracer.mEndPos - offset + Misc::Vec3f(0.f, 0.f, sGroundOffset);
    }

    void MovementSolver::move(
        ActorFrameData& actor, float time, const WorldFrameData& worldData)
    {
        // Reset per-frame data
        actor.mWalkingOnWater = false;
        // Anything to collide with?
        if (actor.mSkipCollisionDetection)
        {
            actor.mPosition += (Misc::Rotation(actor.mRotation.x(), Misc::Vec3f(-1, 0, 0))
                                   * Misc::Rotation(actor.mRotation.y(), Misc::Vec3f(0, 0, -1)))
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
            ? Misc::Vec3f(0, 0, 25)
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

    void MovementSolver::unstuck(ActorFrameData& actor)
    {
        if (actor.mSkipCollisionDetection)
            return;
        Physics::CharacterSettings settings;
        settings.mHeight = 2 * actor.mHalfExtentsZ;
        settings.mCollisionMargin = sCollisionMargin;
        Physics::CharacterMotion motion{ .mPosition = actor.mPosition, .mInertia = actor.mInertia,
            .mIsOnGround = actor.mIsOnGround, .mIsOnSlope = actor.mIsOnSlope };
        const auto& p = actor.mLastStuckPosition;
        Physics::RecoveryState state{ actor.mStuckFrames, { p.x(), p.y(), p.z() } };
        Physics::recoverCharacter(ActorWorld(actor), settings, motion, state, actor.mMovement,
            actor.mRotation.y(), actor.mRotation.x());
        actor.mPosition = motion.mPosition;
        actor.mStuckFrames = state.mAttempts;
        const auto& last = state.mLastPosition;
        actor.mLastStuckPosition.set(last.mX, last.mY, last.mZ);
    }
}
