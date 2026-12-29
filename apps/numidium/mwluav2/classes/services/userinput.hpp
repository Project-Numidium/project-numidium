#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_USERINPUT_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_USERINPUT_HPP

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_sensor.h>

#include "../../enums/inputdevice.hpp"

namespace LuaV2
{
    const char* inputNameOr(const char* name, const char* fallback);
    double controllerAxisValue(const SDL_GamepadAxisEvent& axis);

    enum class InputSignal
    {
        InputBegan,
        InputChanged,
        InputEnded,
        KeyDown,
        KeyUp,
        KeyRepeated,
        TextInput,
        CompositionChanged,
        PointerDown,
        PointerUp,
        PointerMove,
        PointerWheel,
        PointerEntered,
        PointerLeft,
        TouchDown,
        TouchUp,
        TouchMove,
        GamepadConnected,
        GamepadDisconnected,
        GamepadRemapped,
        GamepadButtonDown,
        GamepadButtonUp,
        GamepadAxisChanged,
        GamepadTouchDown,
        GamepadTouchUp,
        GamepadTouchMove,
        GamepadSensorChanged,
        SensorChanged,
        FocusGained,
        FocusLost,
        LastInputDeviceChanged,
        PreferredInputChanged,
        ReservedKeyDown,
        Count
    };

    struct InputEvent
    {
        SDL_Event mRaw;
        InputSignal mSignal;
        std::optional<InputSignal> mPhase;
        std::optional<InputDevice> mDevice;
        std::int64_t mDeviceId = 0;
        std::string mText;
        bool mChangesLastDevice = false;
        SDL_SensorType mSensorType = SDL_SENSOR_UNKNOWN;
        bool mConsumed = false;
        bool isReservedPress() const;
    };

    struct InputCoordinates
    {
        double mUiX;
        double mUiY;
        double mLocalX;
        double mLocalY;
    };

    class UserInput
    {
    public:
        void initialize(SDL_Window* window);
        const InputEvent* observe(const SDL_Event& event, bool consumed = false);
        std::vector<InputEvent> takeEvents();
        std::optional<bool> apply(InputEvent& event);
        using DeviceKey = std::pair<InputDevice, std::int64_t>;
        const std::map<DeviceKey, std::string>& devices() const { return mDevices; }
        const std::optional<DeviceKey>& lastDevice() const { return mLastDevice; }
        std::pair<int, int> pointerPosition() const { return { mPointerX, mPointerY }; }
        PreferredInput preferredInput() const;
        bool gamepadEnabled() const;
        bool isFocused() const { return mFocused; }

    private:
        std::map<DeviceKey, std::string> mDevices;
        std::optional<DeviceKey> mLastDevice;
        std::vector<InputEvent> mEvents;
        Uint32 mWindowId = 0;
        int mPointerX = 0;
        int mPointerY = 0;
        bool mFocused = false;
        bool mCaptureFocused = false;
    };
}

#endif
