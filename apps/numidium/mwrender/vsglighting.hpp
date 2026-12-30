#ifndef NUMIDIUM_MWRENDER_VSGLIGHTING_HPP
#define NUMIDIUM_MWRENDER_VSGLIGHTING_HPP

#include <components/render/lighting.hpp>

namespace MWRender
{
    // std140 layout in lighting.glsl, including the empty grid in previews.
    constexpr unsigned lightGridOffset = 5 + 2 * Render::LightGrid::capacity;
    constexpr unsigned lightingVectors = lightGridOffset + 1 + sizeof(Render::LightGrid) / 16 + 1;
    static_assert(sizeof(Render::LightGrid::Mask) == 16 && lightingVectors * 16 <= 16384);
}
#endif
