#ifndef OPENMW_NETWORK_ACTOR_H
#define OPENMW_NETWORK_ACTOR_H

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

        bool operator==(const ActorState&) const = default;
    };

    enum class MoveAxis : std::uint8_t
    {
        Neutral,
        Negative,
        Positive,
    };

    // One step of movement intent. The server gets the actor from the connection.
    struct MovementIntent
    {
        std::uint32_t mSequence;
        MoveAxis mX;
        MoveAxis mY;
    };
}

#endif
