#ifdef _WIN32
#undef NOGDI
#include <windows.h>
#include <wingdi.h>
#undef RELATIVE
#endif

#include "sdlvideowrapper.hpp"
#include "display.hpp"

#include <components/debug/debuglog.hpp>
#include <components/sdlutil/sdlgraphicswindow.hpp>
#include <components/settings/values.hpp>

#include <algorithm>
#include <cmath>
#include <osgViewer/Viewer>

#include <SDL3/SDL_video.h>

namespace SDLUtil
{

    VideoWrapper::VideoWrapper(SDL_Window* window, osg::ref_ptr<osgViewer::Viewer> viewer)
        : mWindow(window)
        , mViewer(std::move(viewer))
        , mGamma(1.f)
        , mContrast(1.f)
        , mHasSetGammaContrast(false)
    {
#ifdef _WIN32
        const auto dc = static_cast<HDC>(SDL_GetPointerProperty(
            SDL_GetWindowProperties(mWindow), SDL_PROP_WINDOW_WIN32_HDC_POINTER, nullptr));
        if (dc && GetDeviceGammaRamp(dc, mOldSystemGammaRamp))
            mGammaDC = dc;
#endif
    }

    VideoWrapper::~VideoWrapper()
    {
        if (SDL_GetWindowFullscreenMode(mWindow))
            SDL_SetWindowFullscreen(mWindow, false);
#ifdef _WIN32
        if (mHasSetGammaContrast)
            SetDeviceGammaRamp(static_cast<HDC>(mGammaDC), mOldSystemGammaRamp);
#endif
    }

    void VideoWrapper::setSyncToVBlank(VSyncMode vsyncMode)
    {
        osgViewer::Viewer::Windows windows;
        mViewer->getWindows(windows);
        mViewer->stopThreading();
        for (osgViewer::Viewer::Windows::iterator it = windows.begin(); it != windows.end(); ++it)
        {
            osgViewer::GraphicsWindow* win = *it;
            if (GraphicsWindowSDL* sdlWindow = dynamic_cast<GraphicsWindowSDL*>(win))
                sdlWindow->setSyncToVBlank(vsyncMode);
            else
                win->setSyncToVBlank(vsyncMode != VSyncMode::Disabled);
        }
        mViewer->startThreading();
    }

    void VideoWrapper::setGammaContrast(float gamma, float contrast)
    {
#ifdef _WIN32
        if (!mGammaDC || (gamma == mGamma && contrast == mContrast))
            return;

        Uint16 ramp[3][256];
        for (int i = 0; i < 256; ++i)
        {
            const float value = std::clamp((i / 255.f - 0.5f) * contrast + 0.5f, 0.f, 1.f);
            ramp[0][i] = ramp[1][i] = ramp[2][i] = static_cast<Uint16>(std::pow(value, 1.f / gamma) * 65535);
        }
        if (!SetDeviceGammaRamp(static_cast<HDC>(mGammaDC), ramp))
        {
            Log(Debug::Warning) << "Couldn't set display gamma";
            return;
        }
        mGamma = gamma;
        mContrast = contrast;
        mHasSetGammaContrast = true;
#endif
    }

    void rememberWindow(SDL_Window* window)
    {
        const auto flags = SDL_GetWindowFlags(window);
        auto& video = Settings::video();
        if (video.mWindowMode.get() != Settings::WindowMode::Windowed
            || (flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)))
            return;

        const auto display = SDL_GetDisplayForWindow(window);
        SDL_Rect area{};
        if (!SDL_GetDisplayUsableBounds(display, &area))
            return;
        int count = 0;
        std::unique_ptr<SDL_DisplayID[], decltype(&SDL_free)> displays(SDL_GetDisplays(&count), SDL_free);
        for (int i = 0; displays && i < count; ++i)
            if (displays[i] == display)
                video.mScreen.set(i);

        video.mWindowMaximized.set((flags & SDL_WINDOW_MAXIMIZED) != 0);
        if (flags & SDL_WINDOW_MAXIMIZED)
            return;

        int x, y, w, h;
        if (SDL_GetWindowPosition(window, &x, &y) && SDL_GetWindowSizeInPixels(window, &w, &h) && w > 0 && h > 0)
        {
            video.mWindowX.set(x - area.x);
            video.mWindowY.set(y - area.y);
            video.mWindowWidth.set(w);
            video.mWindowHeight.set(h);
        }
    }

    void restoreWindow(SDL_Window* window, int width, int height, bool useSavedPlacement)
    {
        const auto& video = Settings::video();
        const bool saved = useSavedPlacement && video.mWindowWidth > 0 && video.mWindowHeight > 0;
        const bool maximize = useSavedPlacement && video.mWindowMaximized;
        const float density = SDL_GetWindowPixelDensity(window);
        const auto units = [density](int pixels) {
            return density > 0 ? static_cast<int>(std::lround(pixels / density)) : pixels;
        };
        SDL_Rect client{ video.mWindowX, video.mWindowY, units(saved ? video.mWindowWidth.get() : width),
            units(saved ? video.mWindowHeight.get() : height) };
        SDL_Rect area{};
        const auto display = displayId(video.mScreen);
        if (SDL_GetDisplayUsableBounds(display, &area) || SDL_GetDisplayBounds(display, &area))
        {
            int top = 0, left = 0, bottom = 0, right = 0;
            SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
            // Older settings may contain the maximized framebuffer size.
            if (!saved && maximize && (client.w >= area.w - left - right || client.h >= area.h - top - bottom))
            {
                client.w = std::min(client.w, area.w * 4 / 5);
                client.h = std::min(client.h, area.h * 4 / 5);
            }
            client = fitWindow(area, client, top, left, bottom, right, !saved);
            SDL_SetWindowSize(window, client.w, client.h);
            SDL_SetWindowPosition(window, client.x, client.y);
        }
        else
            SDL_SetWindowSize(window, client.w, client.h);
        if (maximize)
            SDL_MaximizeWindow(window);
    }

    void VideoWrapper::setVideoMode(
        int width, int height, Settings::WindowMode windowMode, bool windowBorder, bool resize)
    {
        SDL_SetWindowFullscreen(mWindow, false);
        if (SDL_GetWindowFlags(mWindow) & SDL_WINDOW_MAXIMIZED)
            SDL_RestoreWindow(mWindow);
        SDL_SyncWindow(mWindow);

        if (windowMode == Settings::WindowMode::Fullscreen || windowMode == Settings::WindowMode::WindowedFullscreen)
        {
            if (!enterFullscreen(mWindow, width, height, windowMode == Settings::WindowMode::Fullscreen))
                Log(Debug::Warning) << "Failed to enter fullscreen: " << SDL_GetError();
        }
        else
        {
            SDL_SetWindowBordered(mWindow, windowBorder);
            restoreWindow(mWindow, width, height, !resize);
        }
    }
}
