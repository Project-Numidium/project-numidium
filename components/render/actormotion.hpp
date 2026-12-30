#ifndef NUMIDIUM_COMPONENTS_RENDER_ACTORMOTION_HPP
#define NUMIDIUM_COMPONENTS_RENDER_ACTORMOTION_HPP

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace Render
{
    // Presentation only. Physics, replication and interaction queries retain the authoritative pose.
    struct ActorMotion
    {
        glm::dvec3 mFeet{}, mFrom{}, mTarget{};
        double mYaw = 0, mFromYaw = 0, mTargetYaw = 0;
        double mElapsed = 0;
        std::uint32_t mTravel = 0;
        bool mReady = false;

        struct Step
        {
            double mDistance, mTurn;
            bool mReset;
        };

        Step advance(glm::dvec3 position, double yaw, std::uint32_t travel, double dt, double interval, double limit)
        {
            constexpr double circle = 2 * std::numbers::pi;
            if (!mReady || mTravel != travel || glm::distance(position, mTarget) > limit)
            {
                mReady = true;
                mTravel = travel;
                mFeet = mFrom = mTarget = position;
                mYaw = mFromYaw = mTargetYaw = yaw;
                mElapsed = interval;
                return { 0, 0, true };
            }

            // A new sample can arrive before the last blend finished. Start from the displayed pose.
            if (position != mTarget || yaw != mTargetYaw)
            {
                mFrom = mFeet;
                mFromYaw = mYaw;
                mTarget = position;
                mTargetYaw = yaw;
                mElapsed = 0;
            }
            const auto old = mFeet;
            const double previous = mYaw;
            mElapsed += dt;
            const double t = std::min(mElapsed / interval, 1.);
            mFeet = glm::mix(mFrom, mTarget, t);
            mYaw = mFromYaw + std::remainder(mTargetYaw - mFromYaw, circle) * t;
            return { std::hypot(mFeet.x - old.x, mFeet.y - old.y), mYaw - previous, false };
        }
    };

    inline glm::mat4 blendJoint(const glm::mat4& from, const glm::mat4& to, float weight)
    {
        glm::mat3 a(from), b(to);
        glm::vec3 scale;
        for (int i = 0; i < 3; ++i)
        {
            const float x = glm::length(a[i]), y = glm::length(b[i]);
            if (x == 0 || y == 0)
                return to;
            scale[i] = glm::mix(x, y, weight);
            a[i] /= x;
            b[i] /= y;
        }
        auto result = glm::mat4_cast(glm::slerp(glm::quat_cast(a), glm::quat_cast(b), weight));
        for (int i = 0; i < 3; ++i)
            result[i] *= scale[i];
        result[3] = glm::mix(from[3], to[3], weight);
        return result;
    }
}

#endif
