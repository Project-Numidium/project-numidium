#include "worldsession.hpp"

#include <limits>
#include <stdexcept>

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

    bool WorldSession::activate(DoorActivation request)
    {
        if (request.mId != mDoor.mId || request.mExpectedRevision != mDoor.mRevision
            || mDoor.mRevision == std::numeric_limits<std::uint32_t>::max())
            return false;
        mDoor.mOpen = !mDoor.mOpen;
        ++mDoor.mRevision;
        return true;
    }

    ActorId WorldSession::addPlayer()
    {
        if (mNextActor == 0)
            throw std::runtime_error("Session actor IDs exhausted");
        const auto id = mNextActor++;
        mPlayers.emplace(id, ActorState{ id });
        return id;
    }

    void WorldSession::removePlayer(ActorId id)
    {
        mPlayers.erase(id);
    }

    std::optional<ActorState> WorldSession::movePlayer(ActorId id, MovementIntent intent)
    {
        const auto player = mPlayers.find(id);
        if (player == mPlayers.end() || intent.mSequence <= player->second.mMovementSequence)
            return {};
        auto& actor = player->second;
        const auto step
            = intent.mX != MoveAxis::Neutral && intent.mY != MoveAxis::Neutral ? diagonalStep : straightStep;
        actor.mX = moveAxis(actor.mX, intent.mX, step);
        actor.mY = moveAxis(actor.mY, intent.mY, step);
        actor.mMovementSequence = intent.mSequence;
        return actor;
    }
}
