#ifndef NUMIDIUM_COMPONENTS_SDLUTIL_IMAGETOSURFACE_H
#define NUMIDIUM_COMPONENTS_SDLUTIL_IMAGETOSURFACE_H

#include <memory>

struct SDL_Surface;

#include <components/render/texture.hpp>

namespace SDLUtil
{
    typedef std::unique_ptr<SDL_Surface, void (*)(SDL_Surface*)> SurfaceUniquePtr;

    SurfaceUniquePtr imageToSurface(const Render::Texture& texture);
}

#endif
