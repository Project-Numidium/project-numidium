#include "imagetosurface.hpp"

#include <SDL3/SDL_surface.h>
#include <cstring>
#include <stdexcept>

namespace SDLUtil
{
    SurfaceUniquePtr imageToSurface(const Render::Texture& texture)
    {
        const auto rgba = Render::unpackRgba(texture);
        SurfaceUniquePtr surface(
            SDL_CreateSurface(texture.mWidth, texture.mHeight, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
        if (!surface)
            throw std::runtime_error(SDL_GetError());
        for (unsigned y = 0; y < texture.mHeight; ++y)
            std::memcpy(static_cast<std::uint8_t*>(surface->pixels) + y * surface->pitch,
                rgba.data() + y * texture.mWidth * 4, texture.mWidth * 4);
        return surface;
    }
}
