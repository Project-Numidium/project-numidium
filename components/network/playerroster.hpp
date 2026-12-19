#ifndef NUMIDIUM_NETWORK_PLAYERROSTER_H
#define NUMIDIUM_NETWORK_PLAYERROSTER_H

#include "actor.hpp"
#include "character.hpp"

#include <components/luav2/inventorytypes.hpp>
#include <map>
#include <optional>

namespace Network
{
    struct WorldPosition
    {
        std::int32_t mX = 0;
        std::int32_t mY = 0;
        std::int32_t mZ = 0;
        std::string mCell;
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
        // Keep sub-unit motion across ticks without changing saved positions.
        LuaV2::MovementDelta mRemainder{};
        std::optional<LuaV2::InventoryRequest> mReading;
    };

    class PlayerRoster
    {
    public:
        explicit PlayerRoster(WorldIdentity identity = {});
        const WorldIdentity& identity() const { return mIdentity; }
        const CharacterList& characters(AccountId account) const;
        const ActivePlayer* createCharacter(AccountId account, std::string_view name, std::optional<CharacterId> portable = {});
        bool canAdmit(AccountId account, CharacterId id) const;
        const ActivePlayer* selectCharacter(AccountId account, CharacterId character);
        void removePlayer(ActorId id);
        const std::map<ActorId, ActivePlayer>& players() const { return mPlayers; }

    protected:
        static constexpr std::int32_t positionLimit = 1000000;
        WorldPosition mSpawn;
        WorldIdentity mIdentity;
        std::map<ActorId, ActivePlayer> mPlayers;

    private:
        bool hasPlayer(AccountId account) const;
        const ActivePlayer* spawn(AccountId account, CharacterId character);

        ActorId mNextActor = 1;
    };
}

#endif
