#ifndef NUMIDIUM_NETWORK_PREDICTION_HPP
#define NUMIDIUM_NETWORK_PREDICTION_HPP

#include "movementtick.hpp"
#include <components/misc/vector.hpp>

#include <components/luav2/movement.hpp>


#include <functional>
#include <string>

namespace Network
{
    // Predict a full tick at its start. Only the presentation moves between tick boundaries.
    class Prediction
    {
    public:
        Prediction(ActorId id, Physics::Point feet, Physics::Point inertia = {},
            Physics::RecoveryState recovery = {});
        using Submit = std::function<std::uint32_t(const LuaV2::Movement&)>;
        void advance(const LuaV2::MovementService& rules, double elapsed, LuaV2::Movement input, const Submit& submit);
        std::optional<LuaV2::Movement> reconcile(
            const LuaV2::MovementService& rules, const ActorState& accepted, Physics::Point feet);

        const Misc::Vec3f& position() const { return mPosition; }
        Misc::Vec3f displayPosition() const;
        bool grounded() const { return mGrounded; }
        float verticalVelocity() const { return mInertia.mZ; }
        float speed() const { return mLastStep.length() / static_cast<float>(movementSeconds); }
        void cancelJump() { mJump = false; }

    private:
        void simulate(const LuaV2::MovementService& rules, const LuaV2::Movement& input);
        std::string mActor;
        std::deque<MovementIntent> mPending;
        Misc::Vec3f mPosition;
        Misc::Vec3f mLastStep;
        Misc::Vec3f mCorrection;
        Physics::Point mInertia;
        Physics::RecoveryState mRecovery;
        bool mGrounded = false;
        double mRemaining = 0;
        bool mJump = false;
    };
}
#endif
