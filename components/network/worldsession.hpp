#ifndef OPENMW_NETWORK_WORLDSESSION_H
#define OPENMW_NETWORK_WORLDSESSION_H

#include "actor.hpp"
#include "door.hpp"
#include "identity.hpp"
#include "protocol.hpp"

#include <map>
#include <optional>

namespace Network
{
    // These keys survive disconnects. Runtime actors and input sequences never enter the roster.
    struct WorldIdentity
    {
        WorldId mId = WorldId::generate();
        std::map<AccountId, CharacterId> mDefaultCharacters;
    };

    struct ActivePlayer
    {
        AccountId mAccount;
        CharacterId mCharacter;
        ActorState mActor;
    };

    class WorldSession
    {
    public:
        WorldSession(ContentFingerprint fingerprint, std::uint32_t doorId, WorldIdentity identity = {});
        WorldSession(ContentFingerprint fingerprint, DoorState door, WorldIdentity identity);

        const WorldIdentity& identity() const { return mIdentity; }
        ContentFingerprint fingerprint() const { return mFingerprint; }
        DoorState door() const { return mDoor; }
        bool activate(DoorActivation request);
        const ActivePlayer* addPlayer(AccountId account);
        void removePlayer(ActorId id);
        const std::map<ActorId, ActivePlayer>& players() const { return mPlayers; }
        std::optional<ActorState> movePlayer(ActorId id, MovementIntent intent);

    private:
        WorldIdentity mIdentity;
        ContentFingerprint mFingerprint;
        DoorState mDoor;
        ActorId mNextActor = 1;
        std::map<ActorId, ActivePlayer> mPlayers;
    };
}

#endif
