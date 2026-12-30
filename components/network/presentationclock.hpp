#ifndef NUMIDIUM_NETWORK_PRESENTATIONCLOCK_HPP
#define NUMIDIUM_NETWORK_PRESENTATIONCLOCK_HPP

#include <algorithm>
#include <cmath>

namespace Network
{
    // The server publishes game time in snapshots. Render between them at the
    // supplied rate, correcting delivery jitter without reversing the clock.
    class PresentationClock
    {
    public:
        struct Sample
        {
            double mSimulationSeconds;
            double mGameSeconds;
            double mTimeScale;

            bool operator==(const Sample&) const = default;
        };

        double simulationSeconds() const { return mSample.mSimulationSeconds; }
        double renderedSimulationSeconds() const { return mRenderedSimulation; }
        double renderedSeconds() const
        {
            return mSample.mGameSeconds + (mRenderedSimulation - mSample.mSimulationSeconds) * mSample.mTimeScale;
        }

        // Returns true when a new authoritative sample has arrived.
        bool advance(const Sample& sample, double frameSeconds)
        {
            constexpr double maxLead = 1.0; // Stop predicting if updates stall for a second.
            const bool received = sample != mSample;
            if (received)
            {
                const double elapsed = sample.mSimulationSeconds - mSample.mSimulationSeconds;
                const double expected = mSample.mGameSeconds + elapsed * mSample.mTimeScale;
                // Rest, travel, clock changes and reconnects must take effect immediately.
                const bool reset = mSample.mSimulationSeconds < 0 || elapsed < 0
                    || sample.mTimeScale != mSample.mTimeScale || std::abs(sample.mGameSeconds - expected) > 0.001
                    || mAge >= maxLead;
                mSample = sample;
                mAge = 0;
                if (reset)
                {
                    mRenderedSimulation = sample.mSimulationSeconds;
                    return true;
                }
            }
            else
                mAge += frameSeconds;

            // Smooth in simulation seconds so weather transitions share the same timeline
            // as the sky even when the calendar rate is zero.
            const double target = sample.mSimulationSeconds + mAge;
            const double error = target - (mRenderedSimulation + frameSeconds);
            const double correction = error * (1.0 - std::exp(-frameSeconds / 0.5));
            mRenderedSimulation += frameSeconds + std::clamp(correction, -0.2 * frameSeconds, 0.2 * frameSeconds);
            mRenderedSimulation = std::min(mRenderedSimulation, sample.mSimulationSeconds + maxLead);
            return received;
        }

    private:
        Sample mSample{ -1, 0, 0 };
        double mRenderedSimulation = 0;
        double mAge = 0;
    };
}

#endif
