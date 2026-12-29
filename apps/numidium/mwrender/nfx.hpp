#ifndef NUMIDIUM_MWRENDER_NFX_H
#define NUMIDIUM_MWRENDER_NFX_H

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace MWRender
{
    struct EffectParameter
    {
        std::string mId, mLabel;
        float mMin, mMax, mDefault, mStep;
    };

    struct EffectProgram
    {
        std::string mName, mAuthor, mDescription;
        bool mHdr = false;
        unsigned mDivisor = 1;
        std::vector<EffectParameter> mParameters;
        std::vector<std::uint32_t> mCode;
    };

    struct EffectPass
    {
        std::shared_ptr<const EffectProgram> mProgram;
        std::array<float, 16> mValues{};
    };

    using EffectChain = std::vector<EffectPass>;
    constexpr unsigned maxEffectPasses = 8;

    struct EffectMetrics
    {
        bool mEnabled = false;
        std::optional<double> mTotal;
        std::array<std::optional<double>, maxEffectPasses> mPasses;
    };

    // A null result denotes a file intended for a different game.
    std::shared_ptr<const EffectProgram> compileEffect(const std::string& source, const std::string& game);
}

#endif
