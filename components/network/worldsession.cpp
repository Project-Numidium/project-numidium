#include "worldsession.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace Network
{
    namespace
    {
        constexpr std::int32_t positionLimit = 1000000;
        constexpr std::int32_t straightStep = 32;
        constexpr std::int32_t diagonalStep = 22;

        std::int32_t moveAxis(std::int32_t position, MoveAxis axis, std::int32_t step)
        {
            if (axis == MoveAxis::Negative)
                return std::max(position - step, -positionLimit);
            if (axis == MoveAxis::Positive)
                return std::min(position + step, positionLimit);
            return position;
        }
    }

    WorldSession::WorldSession(ContentFingerprint fingerprint, std::uint32_t doorId, WorldIdentity identity)
        : WorldSession(fingerprint, DoorState{ doorId }, std::move(identity))
    {
    }

    WorldSession::WorldSession(ContentFingerprint fingerprint, DoorState door, WorldIdentity identity)
        : mIdentity(std::move(identity))
        , mFingerprint(fingerprint)
        , mDoor(door)
    {
        std::set<CharacterId> characters;
        for (const auto& entry : mIdentity.mDefaultCharacters)
            if (!characters.insert(entry.second).second)
                throw std::invalid_argument("A character cannot be assigned to multiple accounts");
    }

    bool WorldSession::activate(DoorActivation request)
    {
        if (request.mId != mDoor.mId || request.mExpectedRevision != mDoor.mRevision
            || mDoor.mRevision == std::numeric_limits<std::uint32_t>::max())
            return false;
        mDoor.mOpen = !mDoor.mOpen;
        ++mDoor.mRevision;
        return true;
    }

    const ActivePlayer* WorldSession::addPlayer(AccountId account)
    {
        if (std::ranges::any_of(mPlayers, [&](const auto& entry) { return entry.second.mAccount == account; }))
            return nullptr;
        if (mNextActor == 0)
            throw std::runtime_error("Session actor IDs exhausted");

        auto& roster = mIdentity.mDefaultCharacters;
        auto character = roster.find(account);
        if (character == roster.end())
            character = roster.emplace(account, CharacterId::generate()).first;

        const auto id = mNextActor++;
        const ActivePlayer player{ account, character->second, ActorState{ id } };
        return &mPlayers.emplace(id, player).first->second;
    }

    void WorldSession::removePlayer(ActorId id)
    {
        mPlayers.erase(id);
    }

    std::optional<ActorState> WorldSession::movePlayer(ActorId id, MovementIntent intent)
    {
        const auto player = mPlayers.find(id);
        if (player == mPlayers.end())
            return {};
        auto& actor = player->second.mActor;
        if (intent.mSequence <= actor.mMovementSequence)
            return {};
        const auto step
            = intent.mX != MoveAxis::Neutral && intent.mY != MoveAxis::Neutral ? diagonalStep : straightStep;
        actor.mX = moveAxis(actor.mX, intent.mX, step);
        actor.mY = moveAxis(actor.mY, intent.mY, step);
        actor.mMovementSequence = intent.mSequence;
        return actor;
    }
}
