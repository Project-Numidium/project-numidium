#include "prediction.hpp"
#include <components/misc/vector.hpp>

#include "actorprotocol.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Network
{
    Prediction::Prediction(ActorId id, Physics::Point feet, Physics::Point inertia,
        Physics::RecoveryState recovery)
        : mActor("actor:" + std::to_string(id))
        , mPosition(feet.mX, feet.mY, feet.mZ)
        , mInertia(inertia)
        , mRecovery(recovery)
    {
    }

    Misc::Vec3f Prediction::displayPosition() const
    {
        return mPosition - mLastStep * static_cast<float>(mRemaining / movementSeconds) + mCorrection;
    }

    void Prediction::simulate(const LuaV2::MovementService& rules, const LuaV2::Movement& input)
    {
        const Physics::Point from{ mPosition.x(), mPosition.y(), mPosition.z() };
        const auto delta = rules.simulate(input, movementSeconds, from, mInertia, mActor, mRecovery);
        if (!delta)
        {
            mLastStep = {};
            return;
        }
        mLastStep.set(static_cast<float>(delta->mX), static_cast<float>(delta->mY), static_cast<float>(delta->mZ));
        mPosition += mLastStep;
        mInertia = delta->mInertia;
        mRecovery = delta->mRecovery;
        mGrounded = delta->mGrounded;
    }

    void Prediction::advance(
        const LuaV2::MovementService& rules, double elapsed, LuaV2::Movement input, const Submit& submit)
    {
        elapsed = std::clamp(elapsed, 0., maxCatchUpTicks * movementSeconds);
        mCorrection *= static_cast<float>(std::exp(-elapsed * replicationHz));
        mRemaining -= elapsed;
        mJump |= input.mJump;
        while (mRemaining < -1e-7)
        {
            mRemaining += movementSeconds;
            input.mJump = std::exchange(mJump, false);
            // Predict the exact axes the server will decode.
            input.mForward = decodeAxis(encodeAxis(input.mForward));
            input.mRight = decodeAxis(encodeAxis(input.mRight));
            const auto sequence = submit(input);
            if (mPending.size() >= 120)
            {
                mLastStep = {};
                continue;
            }
            mPending.push_back({ sequence, input });
            simulate(rules, input);
        }
    }

    std::optional<LuaV2::Movement> Prediction::reconcile(
        const LuaV2::MovementService& rules, const ActorState& accepted, Physics::Point feet)
    {
        const auto previous = displayPosition();
        std::optional<LuaV2::Movement> acknowledged;
        while (!mPending.empty() && mPending.front().mSequence <= accepted.mMovementSequence)
        {
            if (mPending.front().mSequence == accepted.mMovementSequence)
                acknowledged = mPending.front().mInput;
            mPending.pop_front();
        }

        mPosition.set(feet.mX, feet.mY, feet.mZ);
        mInertia = accepted.mInertia;
        mRecovery = accepted.mRecovery;
        mGrounded = accepted.mGrounded;
        for (const auto& sample : mPending)
            simulate(rules, sample.mInput);
        mCorrection = {};
        const auto error = previous - displayPosition();
        if (error.length2() <= 64 * 64)
            mCorrection = error;
        return acknowledged;
    }
}
