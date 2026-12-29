#ifndef NUMIDIUM_SDLUTIL_RESERVEDKEYS_HPP
#define NUMIDIUM_SDLUTIL_RESERVEDKEYS_HPP

#include <SDL3/SDL_scancode.h>

namespace SDLUtil
{
    constexpr bool isReservedKey(SDL_Scancode key)
    {
        return key == SDL_SCANCODE_F2 || key == SDL_SCANCODE_F3 || key == SDL_SCANCODE_F4 || key == SDL_SCANCODE_F10;
    }
}
#endif
