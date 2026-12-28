#ifndef NUMIDIUM_COMPONENTS_SDLUTIL_SDLINPUTWRAPPER_H
#define NUMIDIUM_COMPONENTS_SDLUTIL_SDLINPUTWRAPPER_H

#include <functional>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_version.h>

#include "events.hpp"

namespace SDLUtil
{
    /// \brief A wrapper around SDL's event queue, mostly used for handling input-related events.
    class InputWrapper
    {
    public:
        InputWrapper(SDL_Window* window, bool grab);
        ~InputWrapper();
        void setResizeCallback(std::function<void(int, int)> callback) { mResize = std::move(callback); }

        void setMouseEventCallback(MouseListener* listen) { mMouseListener = listen; }
        void setSensorEventCallback(SensorListener* listen) { mSensorListener = listen; }
        void setKeyboardEventCallback(KeyListener* listen) { mKeyboardListener = listen; }
        void setWindowEventCallback(WindowListener* listen) { mWindowListener = listen; }
        void setControllerEventCallback(ControllerListener* listen) { mConListener = listen; }
        void setInputObserver(std::function<void(const SDL_Event&)> observer) { mInputObserver = std::move(observer); }

        void capture(bool windowEventsOnly);
        bool isModifierHeld(int mod);
        bool isKeyDown(SDL_Scancode key);

        void setMouseVisible(bool visible);
        void setMouseRelative(bool relative);
        bool getMouseRelative() { return mMouseRelative; }
        void setGrabPointer(bool grab);

        void warpMouse(int x, int y);

        void updateMouseSettings();

    private:
        void handleWindowEvent(const SDL_Event& evt);

        bool _handleWarpMotion(const SDL_MouseMotionEvent& evt);
        void _wrapMousePointer(const SDL_MouseMotionEvent& evt);
        MouseMotionEvent _packageMouseMotion(const SDL_Event& evt);
        void _setWindowScale();

        SDL_Window* mSDLWindow;
        std::function<void(int, int)> mResize;

        MouseListener* mMouseListener;
        SensorListener* mSensorListener;
        KeyListener* mKeyboardListener;
        WindowListener* mWindowListener;
        ControllerListener* mConListener;
        std::function<void(const SDL_Event&)> mInputObserver;

        Uint16 mWarpX;
        Uint16 mWarpY;
        bool mWarpCompensate;
        bool mWrapPointer;

        bool mAllowGrab;
        bool mWantMouseVisible;
        bool mWantGrab;
        bool mWantRelative;
        bool mGrabPointer;
        bool mMouseRelative;

        bool mFirstMouseMove;

        Sint32 mMouseZ;
        double mPendingWheelY;

        bool mWindowHasFocus;
        bool mMouseInWindow;

        float mScaleX;
        float mScaleY;
    };

}

#endif
