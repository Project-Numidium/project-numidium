#ifndef NUMIDIUM_MISC_STREAMINGPROFILE_H
#define NUMIDIUM_MISC_STREAMINGPROFILE_H

#include <components/debug/debuglog.hpp>

#include <chrono>
#include <cstdlib>
#include <string_view>

namespace Misc
{
    // Inclusive CPU timings. Suppress short operations to keep tracing usable during travel.
    class StreamingProfile
    {
        using Clock = std::chrono::steady_clock;
        std::string_view mStage;
        std::string_view mRegion;
        Clock::time_point mStart{};

    public:
        explicit StreamingProfile(std::string_view stage, std::string_view region = {})
            : mStage(stage)
            , mRegion(region)
        {
            static const bool enabled = std::getenv("NUMIDIUM_STREAM_PROFILE") != nullptr;
            if (enabled)
                mStart = Clock::now();
        }

        ~StreamingProfile()
        {
            if (mStart == Clock::time_point{})
                return;
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - mStart).count();
            if (ms >= 1)
                Log(Debug::Info) << "Streaming " << mStage << " ms=" << ms << " " << mRegion;
        }
    };
}

#endif
