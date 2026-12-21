#ifndef NUMIDIUM_NETWORK_ACTOR_H
#define NUMIDIUM_NETWORK_ACTOR_H

#include <components/luav2/movementtypes.hpp>

#include <cstdint>

namespace Network
{
    using ActorId = std::uint32_t;

    struct ActorState
    {
        ActorId mId;
        std::int32_t mX = 0;
        std::int32_t mY = 0;
        std::uint32_t mMovementSequence = 0;
        std::int32_t mZ = 0;
        float mYaw = 0;
        float mPitch = 0;
        Physics::Point mInertia;
        bool mGrounded = false;
        std::uint32_t mTravelSequence = 0;
        Physics::RecoveryState mRecovery;

        bool operator==(const ActorState&) const = default;
    };

    // One input sample. The server supplies actor identity and elapsed time.
    struct MovementIntent
    {
        std::uint32_t mSequence;
        LuaV2::Movement mInput;
        // Samples from before a teleport must not turn or move the player at the destination.
        std::uint32_t mTravelSequence = 0;
    };
}

#endif
