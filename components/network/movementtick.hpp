#ifndef NUMIDIUM_NETWORK_MOVEMENTTICK_HPP
#define NUMIDIUM_NETWORK_MOVEMENTTICK_HPP

#include "actor.hpp"

#include <chrono>
#include <deque>
#include <optional>

namespace Network
{
    inline constexpr int physicsHz = 60;
    inline constexpr int replicationHz = 20;
    static_assert(physicsHz % replicationHz == 0);
    inline constexpr int stepsPerSnapshot = physicsHz / replicationHz;
    inline constexpr double movementSeconds = 1.0 / physicsHz;
    inline constexpr auto movementInterval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(movementSeconds));
    inline constexpr int maxCatchUpTicks = physicsHz / 5; // Bound stalls and queued input to 200 ms.

    // Preserve distinct commands across short bursts. A late or flooded connection cannot
    // buy extra simulation time or leave seconds of obsolete input waiting to execute.
    class MovementQueue
    {
    public:
        void push(MovementIntent command)
        {
            if (command.mSequence <= mLastSequence)
                return;
            mLastSequence = command.mSequence;
            if (mCommands.size() == maxCatchUpTicks)
            {
                const auto dropped = mCommands.front();
                mCommands.pop_front();
                if (mCommands.front().mTravelSequence == dropped.mTravelSequence)
                    mCommands.front().mInput.mJump |= dropped.mInput.mJump;
            }
            mCommands.push_back(command);
        }

        // Requests follow their movement on the ordered channel. Never wait for a future command.
        bool pending(std::uint32_t sequence) const
        {
            return !mCommands.empty() && sequence >= mCommands.front().mSequence && sequence <= mLastSequence;
        }

        std::optional<MovementIntent> take(std::uint32_t travelSequence)
        {
            while (!mCommands.empty() && mCommands.front().mTravelSequence != travelSequence)
                mCommands.pop_front();
            if (mCommands.empty())
                return {};
            const auto command = mCommands.front();
            mCommands.pop_front();
            return command;
        }

    private:
        std::uint32_t mLastSequence = 0;
        std::deque<MovementIntent> mCommands;
    };
}
#endif
