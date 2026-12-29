#include "character.hpp"
#include <components/misc/vector.hpp>

#include <components/misc/convert.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Physics
{
    namespace
    {
        Misc::Vec3f rotateMovement(const Misc::Vec3f& movement, float yaw, float pitch)
        {
            const auto heading = glm::angleAxis(-double(yaw), glm::dvec3(0, 0, 1));
            const auto tilt = glm::angleAxis(-double(pitch), glm::dvec3(1, 0, 0));
            return Misc::Convert::fromGlm(glm::quat(heading * tilt) * Misc::Convert::toGlm(movement));
        }

        Misc::Vec3f project(const Misc::Vec3f& value, const Misc::Vec3f& normal)
        {
            return normal * (value * normal);
        }

        Misc::Vec3f reject(const Misc::Vec3f& value, const Misc::Vec3f& normal)
        {
            return value - project(value, normal);
        }

        constexpr float stepProbeDistance = 10.f;

        struct Slides
        {
            int mCount = 0;
            Misc::Vec3f mPrevious{ 0, 0, 1 };
            Misc::Vec3f mOlder{ 0, 0, 1 };

            // Retain the last two contact planes so acute seams do not catch the character.
            Misc::Vec3f seamNormal(const Misc::Vec3f& normal)
            {
                const auto previous = mPrevious * normal;
                const auto older = mCount > 1 ? mOlder * normal : 1.f;
                if (older < previous && older <= 0)
                    mPrevious = mOlder;
                const auto other = mPrevious;
                mOlder = mPrevious;
                mPrevious = normal;
                if (mCount++ > 0 && (previous <= 0 || older <= 0))
                    return other;
                return {};
            }
        };

        struct Solver
        {
            const CharacterWorld& world;
            const CharacterSettings& settings;
            const float slopeCos = std::cos(settings.mMaxSlope * std::numbers::pi_v<float> / 180.f);

            bool walkable(const Misc::Vec3f& normal) const { return normal.z() > slopeCos; }
            bool step(Misc::Vec3f& position, Misc::Vec3f& velocity, float& remainingTime, bool onGround,
                bool allowExtraProbes) const;
            Misc::Vec3f wallNormal(Misc::Vec3f normal, bool grounded) const;
            bool slide(Slides& history, const CharacterHit& hit, Misc::Vec3f& position, Misc::Vec3f& velocity,
                const Misc::Vec3f& initialVelocity, bool seenGround, const CharacterMotion& actor) const;
            void finish(CharacterMotion& actor, Misc::Vec3f position, float time, bool forceGroundTest) const;
            void move(CharacterMotion& actor, Misc::Vec3f velocity, float time) const;
        };
    }

    bool Solver::step(
        Misc::Vec3f& position, Misc::Vec3f& velocity, float& remainingTime, bool onGround, bool allowExtraProbes) const
    {
        if (velocity.x() == 0.0 && velocity.y() == 0.0)
            return false;

        // Sweep up, across the obstacle, then down to a walkable surface.
        const auto up = world.sweep(position, position + Misc::Vec3f(0, 0, settings.mStepUp), onGround);
        CharacterHit forward;
        CharacterHit down;
        float upDistance = 0;
        if (up.mFraction >= 1)
            upDistance = settings.mStepUp;
        else if (up.mFraction * settings.mStepUp > settings.mCollisionMargin)
            upDistance = up.mFraction * settings.mStepUp - settings.mCollisionMargin;
        else
        {
            return false;
        }

        auto toMove = velocity * remainingTime;
        // A wall leaning over the stairs can clip the raised hull immediately.
        // Sweep along it using only the tangential part of the intended motion.
        if (settings.mExtraSteps && onGround && up.mFraction < 1 && !up.mActor && !up.mWater
            && std::abs(up.mPlaneNormal.z()) < slopeCos)
        {
            const auto wall = wallNormal(up.mPlaneNormal, true);
            if (toMove * wall < 0)
                toMove = reject(toMove, wall);
        }

        Misc::Vec3f tracerPos = position + Misc::Vec3f(0.0f, 0.0f, upDistance);

        Misc::Vec3f tracerDest;
        auto normalMove = toMove;
        auto moveDistance = normalMove.normalize();
        // Optional longer probes bridge narrow seams in older staircase meshes.
        int attempt = 0;
        float downStepSize = 0;
        while (attempt < 3)
        {
            attempt++;

            if (attempt == 1)
                tracerDest = tracerPos + toMove;
            else if (!settings.mExtraSteps)
            {
                return false;
            }
            else if (attempt == 2)
            {
                moveDistance = stepProbeDistance;
                tracerDest = tracerPos + normalMove * moveDistance;
            }
            else
            {
                moveDistance = 2 * stepProbeDistance;
                tracerDest = tracerPos + normalMove * moveDistance;
            }

            forward = world.sweep(tracerPos, tracerDest);
            if (forward.mFraction < 1)
            {
                // map against what we hit, minus the safety margin
                moveDistance *= forward.mFraction;
                if (moveDistance <= settings.mCollisionMargin) // didn't move enough to accomplish anything
                {
                    return false;
                }

                moveDistance -= settings.mCollisionMargin;
                tracerDest = tracerPos + normalMove * moveDistance;

                // safely eject from what we hit by the safety margin
                auto tempDest = tracerDest + forward.mPlaneNormal * settings.mCollisionMargin * 2;

                const auto tempTracer = world.sweep(tracerDest, tempDest);

                if (tempTracer.mFraction > 0.5f)
                {
                    auto effectiveFraction = tempTracer.mFraction * 2.0f - 1.0f;
                    tracerDest += forward.mPlaneNormal * settings.mCollisionMargin * effectiveFraction;
                }
            }

            if (attempt > 2) // do not allow stepping down below original height for attempt 3
                downStepSize = upDistance;
            else
                downStepSize = moveDistance + upDistance + settings.mStepDown;
            down = world.sweep(tracerDest, tracerDest - Misc::Vec3f(0, 0, downStepSize), onGround);
            if (down.mFraction < 1 && !down.mActor)
            {
                if (walkable(down.mPlaneNormal))
                    break;
                if (onGround && down.mFraction * downStepSize > settings.mGroundOffset
                    && isStepTransition(
                        world, settings, down.mEndPos + Misc::Vec3f(0, 0, settings.mGroundOffset), down))
                    break;
            }

            // Only try the longest probe when pressed against the ledge.
            if (attempt == 2 && moveDistance > upDistance - down.mFraction * downStepSize)
                return false;
            if (!allowExtraProbes || attempt == 3)
                return false;
        }

        const float downDistance = std::max(0.f, down.mFraction * downStepSize - settings.mCollisionMargin);
        if (downDistance - settings.mCollisionMargin - settings.mGroundOffset > upDistance && !onGround)
            return false;

        auto newpos = tracerDest + Misc::Vec3f(0.0f, 0.0f, -downDistance);

        if ((position - newpos).length2() < settings.mCollisionMargin * settings.mCollisionMargin)
            return false;

        if (forward.mFraction < 1)
            velocity = reject(velocity, wallNormal(forward.mPlaneNormal, onGround));
        velocity = reject(velocity, down.mPlaneNormal);

        position = newpos;

        remainingTime *= (1.0f - forward.mFraction); // remaining time is proportional to remaining distance
        return true;
    }

    Misc::Vec3f Solver::wallNormal(Misc::Vec3f normal, bool grounded) const
    {
        // A grounded actor should slide horizontally along steep or slightly overhanging walls.
        if (grounded && !walkable(normal) && normal.z() != 0)
        {
            normal.z() = 0;
            normal.normalize();
        }
        return normal;
    }

    bool Solver::slide(Slides& history, const CharacterHit& hit, Misc::Vec3f& position, Misc::Vec3f& velocity,
        const Misc::Vec3f& initialVelocity, bool seenGround, const CharacterMotion& actor) const
    {
        const float margin = settings.mCollisionMargin;
        if ((position - hit.mEndPos).length2() > margin * margin)
        {
            auto direction = velocity;
            direction.normalize();
            position = hit.mEndPos - direction * margin;
        }

        const auto normal = wallNormal(hit.mPlaneNormal, seenGround);
        const auto other = history.seamNormal(hit.mPlaneNormal);
        auto seam = other ^ hit.mPlaneNormal;
        const bool alongSeam = seam.length2() > 0;
        auto push = normal;
        Misc::Vec3f next = velocity;
        if (alongSeam)
        {
            seam.normalize();
            next = project(velocity, seam);
            push = other + hit.mPlaneNormal;
            push.normalize();
        }
        else if (velocity * normal <= 0)
            next = reject(velocity, normal);

        // Normal clearance prevents snagging in concave geometry such as the railings in Ald'ruhn.
        auto clearance = world.sweep(position, position + push * (margin * 2.f));
        // A near-vertical wall can give the clearance sweep a small vertical component
        // and catch it at the starting contact. Try separating laterally, still sweeping
        // the entire hull so a second obstruction limits the correction.
        if (clearance.mFraction == 0 && hit.mFraction == 0 && !alongSeam && !hit.mActor && !hit.mWater
            && clearance.mObject == hit.mObject && push.z() != 0 && std::abs(push.z()) < slopeCos)
        {
            push.z() = 0;
            clearance = world.sweep(position, position + push * (margin * 2.f));
        }
        position = (position + clearance.mEndPos) / 2.f;
        if (seenGround && next * initialVelocity <= 0.f)
        {
            auto perpendicular = next ^ initialVelocity;
            perpendicular.normalize();
            if (std::abs(perpendicular.z()) > 0.7071f)
                return false;
        }

        // Air control cannot lift the actor up an unwalkable slope. Seams permit vertical motion.
        const bool underwater = position.z() < actor.mSwimLevel + settings.mHeight / 2;
        if (!underwater && !actor.mFlying && !walkable(normal) && !alongSeam)
            next.z() = std::min(next.z(), velocity.z());
        velocity = next;
        return true;
    }

    void Solver::move(CharacterMotion& actor, Misc::Vec3f velocity, float time) const
    {
        const float halfHeight = settings.mHeight * 0.5f;
        const float swimlevel = actor.mSwimLevel + halfHeight;
        actor.mPosition.z() += halfHeight;
        actor.mWalkingOnWater = false;
        const auto initialVelocity = velocity;
        auto newPosition = actor.mPosition;
        float remainingTime = time;
        Slides history;
        bool forceGroundTest = false;
        // Sliding against a wall before reaching a riser must not consume the
        // one extended step attempt available for this movement tick.
        bool triedStep = false;

        for (int iterations = 0; iterations < 8 && remainingTime > 0.0001f; ++iterations)
        {
            Misc::Vec3f nextpos = newPosition + velocity * remainingTime;
            bool underwater = newPosition.z() < swimlevel;

            // If not able to fly, don't allow to swim up into the air
            if (!actor.mFlying && nextpos.z() > swimlevel && underwater)
            {
                const Misc::Vec3f down(0, 0, -1);
                velocity = reject(velocity, down);
                // NOTE: remainingTime is unchanged before the loop continues
                continue; // velocity updated, calculate nextpos again
            }

            // Avoid normalizing near-zero displacements in collision queries.
            if ((newPosition - nextpos).length2() <= 0.0001)
                break;
            const auto tracer = world.sweep(newPosition, nextpos, actor.mIsOnGround);
            if (tracer.mFraction >= 1.f)
            {
                newPosition = tracer.mEndPos;
                break;
            }

            bool seenGround = !actor.mFlying && !underwater
                && ((actor.mIsOnGround && !actor.mIsOnSlope) || walkable(tracer.mPlaneNormal));

            // We hit something. Check if we can step up.
            float hitHeight = tracer.mHitPoint.z() - tracer.mEndPos.z() + halfHeight;
            Misc::Vec3f oldPosition = newPosition;
            bool usedStepLogic = false;
            if (!tracer.mActor)
            {
                if (hitHeight < settings.mStepUp)
                {
                    // Try to step up onto it.
                    // NOTE: this modifies newPosition and velocity on its own if successful
                    usedStepLogic = step(newPosition, velocity, remainingTime, seenGround, !triedStep);
                    triedStep = true;
                }
                world.contact(tracer);
            }
            if (usedStepLogic)
            {
                if (actor.mIsAquatic && newPosition.z() + halfHeight > actor.mWaterlevel)
                    newPosition = oldPosition;
                else if (!actor.mFlying && actor.mPosition.z() >= swimlevel)
                    forceGroundTest = true;
            }
            else
            {
                remainingTime *= 1.f - tracer.mFraction;
                if (!slide(history, tracer, newPosition, velocity, initialVelocity, seenGround, actor))
                    break;
            }
        }

        finish(actor, newPosition, time, forceGroundTest);
    }

    bool isStepTransition(const CharacterWorld& world, const CharacterSettings& settings, const Misc::Vec3f& from,
        const CharacterHit& support)
    {
        if (!settings.mExtraSteps || support.mActor || support.mWater || support.mPlaneNormal.z() <= 0)
            return false;
        const Solver solver{ world, settings };
        // A short steep connector between two walkable treads can catch the rim
        // of the hull. Keep following the actual contact only if both treads
        // are reachable and their total rise fits a single legal step.
        auto downhill = support.mPlaneNormal;
        downhill.z() = 0;
        downhill.normalize();
        downhill *= stepProbeDistance;
        const Misc::Vec3f vertical(0, 0, 1);
        const auto lowerStart = from + downhill;
        if (world.sweep(from, lowerStart).mFraction < 1)
            return false;
        const float depth = std::min(settings.mStepDown, settings.mStepUp) + settings.mGroundOffset;
        const auto lower = world.sweep(lowerStart, lowerStart - vertical * depth);
        if (lower.mFraction >= 1 || lower.mActor || lower.mWater || !solver.walkable(lower.mPlaneNormal)
            || lower.mEndPos.z() >= support.mEndPos.z())
            return false;

        const auto reachesUpper = [&](const Misc::Vec3f& start, const CharacterHit& up) {
            const float rise = up.mFraction * settings.mStepUp - settings.mCollisionMargin;
            if (rise <= 0 || up.mActor || up.mWater)
                return false;
            const auto raised = start + vertical * rise;
            const auto upperStart = raised - downhill;
            if (world.sweep(raised, upperStart).mFraction < 1)
                return false;
            const auto upperEnd = upperStart - vertical * (upperStart.z() - support.mEndPos.z());
            const auto upper = world.sweep(upperStart, upperEnd);
            return upper.mFraction < 1 && !upper.mActor && !upper.mWater && solver.walkable(upper.mPlaneNormal)
                && upper.mEndPos.z() - lower.mEndPos.z() <= settings.mStepUp;
        };
        const auto up = world.sweep(from, from + vertical * settings.mStepUp);
        if (reachesUpper(from, up))
            return true;
        // An overhanging wall can limit the upward probe. Test again at the
        // normal slide clearance without moving the actor.
        if (up.mFraction >= 1 || up.mActor || up.mWater || std::abs(up.mPlaneNormal.z()) >= solver.slopeCos)
            return false;
        const auto inset = from + solver.wallNormal(up.mPlaneNormal, true) * (2 * settings.mCollisionMargin);
        return world.sweep(from, inset).mFraction == 1
            && reachesUpper(inset, world.sweep(inset, inset + vertical * settings.mStepUp));
    }

    void Solver::finish(CharacterMotion& actor, Misc::Vec3f newPosition, float time, bool forceGroundTest) const
    {
        const float halfHeight = settings.mHeight / 2;
        const float swimlevel = actor.mSwimLevel + halfHeight;
        bool isOnGround = false;
        bool isOnSlope = false;
        if (forceGroundTest || (actor.mInertia.z() <= 0.f && newPosition.z() >= swimlevel))
        {
            Misc::Vec3f from = newPosition;
            auto dropDistance = 2 * settings.mGroundOffset + (actor.mIsOnGround ? settings.mStepDown : 0);
            Misc::Vec3f to = newPosition - Misc::Vec3f(0, 0, dropDistance);
            auto tracer = world.sweep(from, to, actor.mIsOnGround);
            if (tracer.mFraction < 1.0f)
            {
                if (!tracer.mActor)
                {
                    isOnGround = true;
                    isOnSlope = !walkable(tracer.mPlaneNormal);
                    const bool transition = isOnSlope && actor.mIsOnGround && !actor.mIsOnSlope && !actor.mFlying
                        && isStepTransition(world, settings, from, tracer);
                    if (transition)
                        isOnSlope = false;
                    // The extended step-down sweep snaps to walkable stairs only. A steep
                    // surface below an edge is not contact until it reaches the feet.
                    if (isOnSlope && tracer.mFraction * dropDistance > 2 * settings.mGroundOffset)
                    {
                        isOnGround = false;
                        isOnSlope = false;
                    }
                    if (isOnGround && !actor.mFlying)
                        actor.mStandingOn = tracer.mObject;

                    if (isOnGround && tracer.mWater)
                        actor.mWalkingOnWater = true;
                    if (isOnGround && !actor.mFlying && !isOnSlope)
                    {
                        if (tracer.mFraction * dropDistance > settings.mGroundOffset)
                            newPosition.z() = tracer.mEndPos.z() + settings.mGroundOffset;
                        else if (transition)
                        {
                            // Preserve clearance instead of starting a lift embedded in the steep face.
                            const auto target = tracer.mEndPos + Misc::Vec3f(0, 0, settings.mGroundOffset);
                            if (target.z() > newPosition.z())
                                newPosition = world.sweep(newPosition, target).mEndPos;
                        }
                        else
                        {
                            // The downward sweep already cleared the gap to the floor. Start
                            // the lift here, since placing the hull flush against a rounded
                            // slope can make every following sweep hit at fraction zero.
                            const auto top = tracer.mEndPos + Misc::Vec3f(0, 0, 2 * settings.mGroundOffset);
                            const auto clearance = world.sweep(newPosition, top);
                            newPosition = (tracer.mEndPos + clearance.mEndPos) / 2.f;
                        }
                    }
                }
                else
                {
                    // Vanilla allows actors to float on top of other actors. Do not push them off.
                    if (!actor.mFlying && walkable(tracer.mPlaneNormal)
                        && tracer.mEndPos.z() + settings.mGroundOffset <= newPosition.z())
                        newPosition.z() = tracer.mEndPos.z() + settings.mGroundOffset;

                    isOnGround = false;
                }
            }
            // forcibly treat stuck actors as if they're on flat ground because buggy collisions when inside of things
            // can/will break ground detection
            if (actor.mStuck)
            {
                isOnGround = true;
                isOnSlope = false;
            }
        }

        if ((isOnGround && !isOnSlope) || newPosition.z() < swimlevel || actor.mFlying)
            actor.mInertia = Misc::Vec3f(0.f, 0.f, 0.f);
        else
        {
            actor.mInertia.z() -= time * settings.mGravity;
            if (actor.mInertia.z() < 0)
                actor.mInertia.z() *= actor.mSlowFall;
            actor.mInertia.z() = std::max(actor.mInertia.z(), settings.mMaxFallSpeed);
            if (actor.mSlowFall < 1.f)
            {
                actor.mInertia.x() *= actor.mSlowFall;
                actor.mInertia.y() *= actor.mSlowFall;
            }
        }

        actor.mIsOnGround = isOnGround;
        actor.mIsOnSlope = isOnSlope;

        actor.mPosition = newPosition;
        actor.mPosition.z() -= halfHeight; // vanilla-accurate
    }

    void recoverCharacter(const CharacterWorld& world, const CharacterSettings& settings, CharacterMotion& actor,
        RecoveryState& state, const Misc::Vec3f& movement, float yaw, float pitch)
    {
        actor.mStuck = state.mAttempts != 0;
        if (movement.length2() == 0)
            return;
        const auto& feet = actor.mPosition;
        if (state.mAttempts >= RecoveryState::maxAttempts)
        {
            const auto& p = state.mLastPosition;
            if ((feet - Misc::Vec3f(p.mX, p.mY, p.mZ)).length2() < 100)
                return;
            state = {};
        }

        // Estimate intent before the movement solver updates jump inertia.
        Misc::Vec3d velocity = rotateMovement(movement, yaw, pitch);
        if (!actor.mIsOnGround || actor.mIsOnSlope)
            velocity += actor.mInertia;
        const Misc::Vec3f half(0, 0, settings.mHeight / 2);
        const auto center = feet + half;
        Misc::Vec3d delta, limit;
        const auto measure = [&](const Misc::Vec3f& at, bool accumulate) {
            float deepest = 0;
            world.penetrations(at, [&](Point n, float depth) {
                const Misc::Vec3d normal(n.mX, n.mY, n.mZ);
                if (depth <= 0 || normal * velocity > 0)
                    return; // Already moving out of this contact.
                deepest = std::max(deepest, depth);
                if (!accumulate)
                    return;
                const auto push = normal * depth;
                delta += push;
                for (unsigned i = 0; i < 3; ++i)
                    limit[i] = std::max(limit[i], std::abs(push[i]));
            });
            return deepest;
        };
        const float initial = measure(center, true);
        actor.mStuck = initial > 0;
        if (!actor.mStuck)
        {
            state = {};
            return;
        }
        ++state.mAttempts;
        state.mLastPosition = { feet.x(), feet.y(), feet.z() };

        // Bound the summed correction by the largest individual push on each axis.
        for (unsigned i = 0; i < 3; ++i)
            if (std::abs(delta[i]) > limit[i])
                delta *= limit[i] / std::abs(delta[i]);
        for (auto offset : { delta, Misc::Vec3d(0, 0, std::abs(delta.z())), Misc::Vec3d(0, 0, 10) })
        {
            if (offset.length2() == 0)
                continue;
            offset += offset * (settings.mCollisionMargin / offset.length());
            const Misc::Vec3f candidate = Misc::Vec3d(center) + offset;
            if (measure(candidate, false) < initial)
            {
                actor.mPosition = candidate - half;
                return;
            }
        }
    }

    Misc::Vec3f characterVelocity(CharacterMotion& actor, const Misc::Vec3f& movement, float yaw, float pitch)
    {
        if (actor.mPosition.z() < actor.mSwimLevel || actor.mFlying)
            return rotateMovement(movement, yaw, pitch);

        auto velocity = rotateMovement(movement, yaw, 0.f);
        if (velocity.z() > 0
            && ((actor.mIsOnGround && !actor.mIsOnSlope)
                || (actor.mIsOnSlope && velocity.z() + actor.mInertia.z() <= -velocity.z())))
            actor.mInertia = velocity;
        else if (!actor.mIsOnGround || actor.mIsOnSlope)
            velocity += actor.mInertia;
        return velocity;
    }

    void moveCharacter(const CharacterWorld& world, const CharacterSettings& settings, CharacterMotion& actor,
        Misc::Vec3f velocity, float time)
    {
        Solver{ world, settings }.move(actor, velocity, time);
    }
}
