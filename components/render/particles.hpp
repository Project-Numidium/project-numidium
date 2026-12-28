#ifndef NUMIDIUM_COMPONENTS_RENDER_PARTICLES_HPP
#define NUMIDIUM_COMPONENTS_RENDER_PARTICLES_HPP

#include <array>

namespace Render
{
    // Owned values for a single live sprite. No pointers into emitter storage.
    struct Particle
    {
        std::array<float, 4> mPositionSize;
        std::array<float, 4> mColor;
        std::array<float, 4> mTile;
        std::array<float, 4> mAxisXFixed;
        std::array<float, 4> mAxisY;
    };
}

#endif
