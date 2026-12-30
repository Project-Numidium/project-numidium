#ifndef NUMIDIUM_ESM4_SOUNDPARAMS_H
#define NUMIDIUM_ESM4_SOUNDPARAMS_H
#include "loadsoun.hpp"
#include <algorithm>
#include <cmath>
namespace ESM4
{
    struct SoundParams
    {
        float mVolume;
        float mNear;
        float mFar;
    };

    inline SoundParams soundParams(const Sound::SNDX& data)
    {
        const float gain = std::pow(10.f, -static_cast<float>(data.staticAttenuation) / 2000.f);
        if (!data.maxAttenuation)
            return { gain, 150.f, 2000.f };
        const auto nearDistance = std::max(1.f, data.minAttenuation * 5.f);
        return { gain, nearDistance, std::max(nearDistance, data.maxAttenuation * 100.f) };
    }
}
#endif
