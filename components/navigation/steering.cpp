#include "steering.hpp"
#include <components/misc/vector.hpp>

#include <cmath>
#include <iterator>

namespace Navigation
{
    namespace
    {
        // NOTE: determined empirically but probably need further tweaking
        constexpr float distanceSameSpot = 0.5f;
        constexpr float durationSameSpot = 1.5f;
        constexpr float durationToEvade = 1;

        struct EvadeDirection
        {
            float mMovementX;
            float mMovementY;
            bool Directions::* mRequiredAnimation;
        };

        constexpr EvadeDirection evadeDirections[] = {
            { 1.0f, 1.0f, &Directions::mForward }, // move to right and forward
            { 1.0f, 0.0f, &Directions::mRight }, // move to right
            { 1.0f, -1.0f, &Directions::mBack }, // move to right and backwards
            { 0.0f, -1.0f, &Directions::mBack }, // move backwards
            { -1.0f, -1.0f, &Directions::mBack }, // move to left and backwards
            { -1.0f, 0.0f, &Directions::mLeft }, // move to left
            { -1.0f, 1.0f, &Directions::mForward }, // move to left and forward
        };
    }

    float turnDelta(float diff, float speed, float duration, bool smooth)
    {
        float limit = getAngularVelocity(speed) * duration;
        if (smooth)
            limit *= std::min(std::abs(diff) / std::numbers::pi_v<float> + 0.1f, 0.5f);
        return std::clamp(diff, -limit, limit);
    }

    float pointTolerance(float speed, float duration, float radius)
    {
        return std::max(1.f, 2 * speed * duration + 1.2f * radius);
    }

    Misc::Vec2f smoothMovement(float angle, float distanceSquared)
    {
        constexpr float turnDistance = 150;
        if (std::cos(angle) < -0.1f)
            return {};
        if (distanceSquared > turnDistance * turnDistance)
            return { 0, 1 };
        return { std::sin(angle), std::max(std::cos(angle), 0.f) };
    }

    Obstacle::Obstacle()
        : mEvadeDirectionIndex(std::size(evadeDirections) - 1)
    {
    }

    void Obstacle::clear()
    {
        mWalkState = WalkState::Initial;
    }

    bool Obstacle::isEvading() const
    {
        return mWalkState == WalkState::Evade;
    }

    /*
     * input   - actor, duration (time since last check)
     * output  - true if evasive action needs to be taken
     *
     * Walking state transitions (player greeting check not shown):
     *
     * Initial ----> Norm  <--------> CheckStuck -------> Evade ---+
     *               ^ ^ | f             ^   |       t    ^   |    |
     *               | | |               |   |            |   |    |
     *               | +-+               +---+            +---+    | u
     *               | any                < t              < u     |
     *               +---------------------------------------------+
     *
     * f = one reaction time
     * t = how long before considered stuck
     * u = how long to move sideways
     *
     */
    void Obstacle::update(
        const Misc::Vec3f& position, const Misc::Vec3f& destination, float speed, float duration, Directions directions)
    {
        if (mWalkState == WalkState::Initial)
        {
            mWalkState = WalkState::Norm;
            mStateDuration = 0;
            mPrev = position;
            mInitialDistance = (destination - position).length();
            mDestination = destination;
            return;
        }

        if (mWalkState != WalkState::Evade)
        {
            if (mDestination != destination)
            {
                mInitialDistance = (destination - mPrev).length();
                mDestination = destination;
            }

            const float distSameSpot = distanceSameSpot * speed * duration;
            const float prevDistance = (destination - mPrev).length();
            const float currentDistance = (destination - position).length();
            const float movedDistance = prevDistance - currentDistance;
            const float movedFromInitialDistance = mInitialDistance - currentDistance;

            mPrev = position;

            if (movedDistance >= distSameSpot && movedFromInitialDistance >= distSameSpot)
            {
                mWalkState = WalkState::Norm;
                mStateDuration = 0;
                return;
            }

            if (mWalkState == WalkState::Norm)
            {
                mWalkState = WalkState::CheckStuck;
                mStateDuration = duration;
                mInitialDistance = (destination - position).length();
                return;
            }

            mStateDuration += duration;
            if (mStateDuration < durationSameSpot)
            {
                return;
            }

            mWalkState = WalkState::Evade;
            mStateDuration = 0;
            std::size_t newEvadeDirectionIndex = mEvadeDirectionIndex;
            do
            {
                ++newEvadeDirectionIndex;
                if (newEvadeDirectionIndex == std::size(evadeDirections))
                    newEvadeDirectionIndex = 0;
                if (directions.*evadeDirections[newEvadeDirectionIndex].mRequiredAnimation)
                    break;
            } while (mEvadeDirectionIndex != newEvadeDirectionIndex);
            return;
        }

        mStateDuration += duration;
        if (mStateDuration >= durationToEvade)
        {
            // tried to evade, assume all is ok and start again
            mWalkState = WalkState::Norm;
            mStateDuration = 0;
            mPrev = position;
        }
    }

    Misc::Vec2f Obstacle::evasion() const
    {
        const auto& direction = evadeDirections[mEvadeDirectionIndex];
        return { direction.mMovementX, direction.mMovementY };
    }
}
