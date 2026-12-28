#ifndef NUMIDIUM_COMPONENTS_SDLUTIL_SDLVIDEOWRAPPER_H
#define NUMIDIUM_COMPONENTS_SDLUTIL_SDLVIDEOWRAPPER_H

#include <SDL3/SDL_stdinc.h>

struct SDL_Window;

namespace Settings
{
    enum class WindowMode;
}

namespace SDLUtil
{
    void rememberWindow(SDL_Window* window);
    void restoreWindow(SDL_Window* window, int width, int height, bool useSavedPlacement);

    class VideoWrapper
    {
    public:
        explicit VideoWrapper(SDL_Window* window);
        ~VideoWrapper();

        void setGammaContrast(float gamma, float contrast);

        void setVideoMode(int width, int height, Settings::WindowMode windowMode, bool windowBorder, bool resize);

    private:
        SDL_Window* mWindow;

        float mGamma;
        float mContrast;
        bool mHasSetGammaContrast;

        // Store system gamma ramp on window creation. Restore system gamma ramp on exit
        void* mGammaDC = nullptr;
        Uint16 mOldSystemGammaRamp[256 * 3];
    };

}

#endif
