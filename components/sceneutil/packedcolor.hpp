#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_PACKEDCOLOR_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_PACKEDCOLOR_HPP

#include <components/misc/vector.hpp>

namespace SceneUtil
{
    inline float unpackColorComponent(unsigned int value, unsigned int shift)
    {
        return float((value >> shift) & 0xFFu) / 255.0f;
    }

    inline Misc::Vec4f colourFromRGB(unsigned int clr)
    {
        Misc::Vec4f colour(
            ((clr >> 0) & 0xFF) / 255.0f, ((clr >> 8) & 0xFF) / 255.0f, ((clr >> 16) & 0xFF) / 255.0f, 1.f);
        return colour;
    }

    inline Misc::Vec4f colourFromRGBA(unsigned int value)
    {
        return Misc::Vec4f(unpackColorComponent(value, 0), unpackColorComponent(value, 8),
            unpackColorComponent(value, 16), unpackColorComponent(value, 24));
    }

}
#endif
