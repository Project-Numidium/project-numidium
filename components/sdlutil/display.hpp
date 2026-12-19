#ifndef NUMIDIUM_COMPONENTS_SDLUTIL_DISPLAY_H
#define NUMIDIUM_COMPONENTS_SDLUTIL_DISPLAY_H

#include <SDL3/SDL_video.h>

#include <algorithm>
#include <memory>

namespace SDLUtil
{
    // SDL positions the client area. Leave room for the window manager's frame on every edge.
    inline SDL_Rect fitWindow(SDL_Rect area, SDL_Rect client, int top, int left, int bottom, int right, bool center)
    {
        const int width = std::max(1, area.w - left - right);
        const int height = std::max(1, area.h - top - bottom);
        client.w = std::clamp(client.w, 1, width);
        client.h = std::clamp(client.h, 1, height);
        client.x = area.x + (center ? left + (width - client.w) / 2 : std::clamp(client.x, left, left + width - client.w));
        client.y = area.y + (center ? top + (height - client.h) / 2 : std::clamp(client.y, top, top + height - client.h));
        return client;
    }

    // Settings store a zero-based screen number. SDL display IDs only last until disconnection.
    inline SDL_DisplayID displayId(int screen)
    {
        int count = 0;
        std::unique_ptr<SDL_DisplayID[], decltype(&SDL_free)> displays(SDL_GetDisplays(&count), SDL_free);
        return displays && screen >= 0 && screen < count ? displays[screen] : SDL_GetPrimaryDisplay();
    }

    inline auto displayModes(int screen, int& count)
    {
        return std::unique_ptr<SDL_DisplayMode*[], decltype(&SDL_free)>(
            SDL_GetFullscreenDisplayModes(displayId(screen), &count), SDL_free);
    }

    inline bool enterFullscreen(SDL_Window* window, int width, int height, bool exclusive)
    {
        SDL_DisplayMode mode{};
        if (exclusive && !SDL_GetClosestFullscreenDisplayMode(
                SDL_GetDisplayForWindow(window), width, height, 0, true, &mode))
            return false;
        return SDL_SetWindowFullscreenMode(window, exclusive ? &mode : nullptr)
            && SDL_SetWindowFullscreen(window, true);
    }
}

#endif
