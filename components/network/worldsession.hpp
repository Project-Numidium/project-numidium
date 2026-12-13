#ifndef OPENMW_NETWORK_WORLDSESSION_H
#define OPENMW_NETWORK_WORLDSESSION_H

#include "actor.hpp"
#include "character.hpp"
#include "door.hpp"
#include "identity.hpp"
#include "protocol.hpp"

#include <map>
#include <memory>
#include <optional>

namespace Network
{
    namespace Scripting
    {
        struct Bundle;
    }

    struct WorldPosition
    {
        std::int32_t mX = 0;
        std::int32_t mY = 0;
    };

    // These keys survive disconnects. Runtime actors and input sequences never enter the roster.
    struct WorldIdentity
    {
        WorldId mId = WorldId::generate();
        std::map<AccountId, CharacterList> mCharacters;
        std::map<CharacterId, WorldPosition> mPositions;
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
        WorldSession(ContentFingerprint fingerprint, std::uint32_t doorId, WorldIdentity identity = {},
            std::shared_ptr<const Scripting::Bundle> scripts = {});
        WorldSession(ContentFingerprint fingerprint, DoorState door, WorldIdentity identity,
            std::shared_ptr<const Scripting::Bundle> scripts = {});

        const WorldIdentity& identity() const { return mIdentity; }
        const auto& scripts() const { return mScripts; }
        ContentFingerprint fingerprint() const { return mFingerprint; }
        DoorState door() const { return mDoor; }
        bool activate(DoorActivation request);
        const CharacterList& characters(AccountId account) const;
        const ActivePlayer* createCharacter(AccountId account, std::string_view name);
        const ActivePlayer* selectCharacter(AccountId account, CharacterId character);
        void removePlayer(ActorId id);
        const std::map<ActorId, ActivePlayer>& players() const { return mPlayers; }
        std::optional<ActorState> movePlayer(ActorId id, MovementIntent intent);

    private:
        bool hasPlayer(AccountId account) const;
        const ActivePlayer* spawn(AccountId account, CharacterId character);

        WorldIdentity mIdentity;
        std::shared_ptr<const Scripting::Bundle> mScripts;
        ContentFingerprint mFingerprint;
        DoorState mDoor;
        ActorId mNextActor = 1;
        std::map<ActorId, ActivePlayer> mPlayers;
    };
}

#endif
