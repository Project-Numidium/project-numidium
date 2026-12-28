#ifndef NUMIDIUM_COMPONENTS_MISC_FRAMEHISTORY_HPP
#define NUMIDIUM_COMPONENTS_MISC_FRAMEHISTORY_HPP

#include "framestats.hpp"

#include <array>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <ostream>
#include <set>

namespace Misc
{
    // Timing results from the simulation and GPU can arrive several frames late.
    class FrameHistory final : public FrameStats
    {
        struct Frame
        {
            std::optional<unsigned> mNumber;
            std::map<std::string, double> mValues;
        };

        mutable std::mutex mMutex;
        std::array<Frame, 32> mFrames;
        std::set<std::string> mCategories;

    public:
        bool collectStats(const std::string& category) const override
        {
            std::lock_guard lock(mMutex);
            return mCategories.contains(category);
        }

        void collectStats(const std::string& category, bool enable)
        {
            std::lock_guard lock(mMutex);
            if (enable)
                mCategories.insert(category);
            else
                mCategories.erase(category);
        }

        void setAttribute(unsigned number, const std::string& name, double value) override
        {
            std::lock_guard lock(mMutex);
            auto& frame = mFrames[number % mFrames.size()];
            if (frame.mNumber != number)
            {
                // A late measurement must never evict a newer frame from the ring.
                if (frame.mNumber && number - *frame.mNumber > std::numeric_limits<unsigned>::max() / 2)
                    return;
                frame.mNumber = number;
                frame.mValues.clear();
            }
            frame.mValues[name] = value;
        }

        void report(std::ostream& stream, unsigned number) const
        {
            std::map<std::string, double> values;
            {
                std::lock_guard lock(mMutex);
                const auto& frame = mFrames[number % mFrames.size()];
                if (frame.mNumber != number)
                    return;
                values = frame.mValues;
            }
            stream << "Stats Viewer FrameNumber " << number << '\n';
            for (const auto& [name, value] : values)
                stream << "    " << name << ' ' << value << '\n';
        }
    };
}

#endif
