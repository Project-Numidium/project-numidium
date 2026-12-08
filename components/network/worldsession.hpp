#ifndef OPENMW_NETWORK_WORLDSESSION_H
#define OPENMW_NETWORK_WORLDSESSION_H

#include "actor.hpp"
#include "door.hpp"
#include "protocol.hpp"

#include <map>
#include <optional>

namespace Network
{
    // Replicated world state for the headless session.
    class WorldSession
    {
    public:
        WorldSession(ContentFingerprint fingerprint, std::uint32_t doorId)
            : mFingerprint(fingerprint)
            , mDoor{ doorId }
        {
        }

        ContentFingerprint fingerprint() const { return mFingerprint; }
        DoorState door() const { return mDoor; }
        bool activate(DoorActivation request);
        ActorId addPlayer();
        void removePlayer(ActorId id);
        const std::map<ActorId, ActorState>& players() const { return mPlayers; }
        std::optional<ActorState> movePlayer(ActorId id, MovementIntent intent);

    private:
        ContentFingerprint mFingerprint;
        DoorState mDoor;
        ActorId mNextActor = 1;
        std::map<ActorId, ActorState> mPlayers;
    };
}

#endif
