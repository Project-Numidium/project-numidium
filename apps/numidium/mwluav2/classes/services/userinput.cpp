#include "userinput.hpp"

#include <components/sdlutil/reservedkeys.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_sensor.h>
#include <SDL3/SDL_touch.h>
#include <SDL3/SDL_video.h>

namespace LuaV2
{
    bool InputEvent::isReservedPress() const
    {
        return !mConsumed && mSignal == InputSignal::KeyDown && SDLUtil::isReservedKey(mRaw.key.scancode);
    }

    namespace
    {
        using enum InputSignal;
        using enum InputDevice;

        Uint32 eventWindow(const SDL_Event& event)
        {
            switch (event.type)
            {
                case SDL_EVENT_KEY_DOWN:
                case SDL_EVENT_KEY_UP:
                    return event.key.windowID;
                case SDL_EVENT_TEXT_INPUT:
                    return event.text.windowID;
                case SDL_EVENT_TEXT_EDITING:
                    return event.edit.windowID;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                case SDL_EVENT_MOUSE_BUTTON_UP:
                    return event.button.windowID;
                case SDL_EVENT_MOUSE_MOTION:
                    return event.motion.windowID;
                case SDL_EVENT_MOUSE_WHEEL:
                    return event.wheel.windowID;
                case SDL_EVENT_FINGER_DOWN:
                case SDL_EVENT_FINGER_UP:
                case SDL_EVENT_FINGER_MOTION:
                    return event.tfinger.windowID;
                case SDL_EVENT_WINDOW_MOUSE_ENTER:
                case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                case SDL_EVENT_WINDOW_FOCUS_GAINED:
                case SDL_EVENT_WINDOW_FOCUS_LOST:
                    return event.window.windowID;
                default:
                    return 0;
            }
        }

        bool isTrigger(Uint8 axis)
        {
            return axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
        }

        std::optional<InputEvent> classify(const SDL_Event& event)
        {
            const auto make = [&](InputSignal signal, std::optional<InputDevice> device = {}, std::int64_t id = 0,
                                  std::optional<InputSignal> phase = {}, bool active = false) {
                return InputEvent{ event, signal, phase, device, id, {}, active };
            };
            switch (event.type)
            {
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.repeat)
                        return make(KeyRepeated, Keyboard);
                    return make(KeyDown, Keyboard, 0, InputBegan, true);
                case SDL_EVENT_KEY_UP:
                    if (!event.key.repeat)
                        return make(KeyUp, Keyboard, 0, InputEnded);
                    return {};
                case SDL_EVENT_TEXT_INPUT:
                    return make(TextInput, Keyboard);
                case SDL_EVENT_TEXT_EDITING:
                    return make(CompositionChanged, Keyboard);
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    return make(
                        PointerDown, Pointer, event.button.which, InputBegan, event.button.which != SDL_TOUCH_MOUSEID);
                case SDL_EVENT_MOUSE_BUTTON_UP:
                    return make(PointerUp, Pointer, event.button.which, InputEnded);
                case SDL_EVENT_MOUSE_MOTION:
                    return make(PointerMove, Pointer, event.motion.which, InputChanged,
                        event.motion.which != SDL_TOUCH_MOUSEID && (event.motion.xrel != 0 || event.motion.yrel != 0));
                case SDL_EVENT_MOUSE_WHEEL:
                    return make(PointerWheel, Pointer, event.wheel.which, InputChanged,
                        event.wheel.which != SDL_TOUCH_MOUSEID
                            && (event.wheel.x != 0 || event.wheel.y != 0));
                case SDL_EVENT_FINGER_DOWN:
                    return make(TouchDown, Touch, event.tfinger.touchID, InputBegan,
                        event.tfinger.touchID != SDL_MOUSE_TOUCHID);
                case SDL_EVENT_FINGER_UP:
                    return make(TouchUp, Touch, event.tfinger.touchID, InputEnded);
                case SDL_EVENT_FINGER_MOTION:
                    return make(TouchMove, Touch, event.tfinger.touchID, InputChanged,
                        event.tfinger.touchID != SDL_MOUSE_TOUCHID);
                case SDL_EVENT_GAMEPAD_ADDED:
                {
                    const auto id = event.gdevice.which;
                    if (id == 0)
                        return {};
                    auto result = make(GamepadConnected, Controller, id);
                    result.mText = inputNameOr(SDL_GetGamepadNameForID(event.gdevice.which), "Gamepad");
                    return result;
                }
                case SDL_EVENT_GAMEPAD_REMOVED:
                    return make(GamepadDisconnected, Controller, event.gdevice.which);
                case SDL_EVENT_GAMEPAD_REMAPPED:
                    return make(GamepadRemapped, Controller, event.gdevice.which);
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                    return make(GamepadButtonDown, Controller, event.gbutton.which, InputBegan, true);
                case SDL_EVENT_GAMEPAD_BUTTON_UP:
                    return make(GamepadButtonUp, Controller, event.gbutton.which, InputEnded);
                case SDL_EVENT_GAMEPAD_AXIS_MOTION:
                    return make(GamepadAxisChanged, Controller, event.gaxis.which, InputChanged,
                        std::abs(controllerAxisValue(event.gaxis)) >= 0.2);
                case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
                    return make(GamepadTouchDown, Controller, event.gtouchpad.which, InputBegan, true);
                case SDL_EVENT_GAMEPAD_TOUCHPAD_UP:
                    return make(GamepadTouchUp, Controller, event.gtouchpad.which, InputEnded);
                case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
                    return make(GamepadTouchMove, Controller, event.gtouchpad.which, InputChanged, true);
                case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
                    return make(GamepadSensorChanged, Controller, event.gsensor.which, InputChanged);
                case SDL_EVENT_SENSOR_UPDATE:
                    return make(SensorChanged, Sensor, event.sensor.which, InputChanged);
                case SDL_EVENT_WINDOW_MOUSE_ENTER:
                    return make(PointerEntered, Pointer);
                case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                    return make(PointerLeft, Pointer);
                case SDL_EVENT_WINDOW_FOCUS_GAINED:
                    return make(FocusGained);
                case SDL_EVENT_WINDOW_FOCUS_LOST:
                    return make(FocusLost);
                default:
                    return {};
            }
        }

    }

    const char* inputNameOr(const char* name, const char* fallback)
    {
        return name && *name ? name : fallback;
    }

    double controllerAxisValue(const SDL_GamepadAxisEvent& axis)
    {
        if (isTrigger(axis.axis))
            return std::max(0, static_cast<int>(axis.value)) / 32767.0;
        return axis.value / (axis.value < 0 ? 32768.0 : 32767.0);
    }

    void UserInput::initialize(SDL_Window* window)
    {
        mWindowId = SDL_GetWindowID(window);
        mFocused = mCaptureFocused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
        float x = 0, y = 0;
        SDL_GetMouseState(&x, &y);
        mPointerX = static_cast<int>(x);
        mPointerY = static_cast<int>(y);
        mDevices[{ Keyboard, 0 }] = "Keyboard";
        mDevices[{ Pointer, 0 }] = "Mouse";

        int count = 0;
        SDL_JoystickID* gamepads = SDL_GetGamepads(&count);
        for (int i = 0; gamepads && i < count; ++i)
            mDevices[{ Controller, gamepads[i] }] = inputNameOr(SDL_GetGamepadNameForID(gamepads[i]), "Gamepad");
        SDL_free(gamepads);

        SDL_TouchID* touches = SDL_GetTouchDevices(&count);
        for (int i = 0; touches && i < count; ++i)
        {
            if (touches[i] != SDL_MOUSE_TOUCHID)
                mDevices[{ Touch, static_cast<std::int64_t>(touches[i]) }] = inputNameOr(SDL_GetTouchDeviceName(touches[i]), "Touch");
        }
        SDL_free(touches);

        SDL_SensorID* sensors = SDL_GetSensors(&count);
        for (int i = 0; sensors && i < count; ++i)
            mDevices[{ Sensor, sensors[i] }] = inputNameOr(SDL_GetSensorNameForID(sensors[i]), "Sensor");
        SDL_free(sensors);
    }

    const InputEvent* UserInput::observe(const SDL_Event& event, bool consumed)
    {
        const Uint32 window = eventWindow(event);
        if (window && window != mWindowId)
            return nullptr;
        auto input = classify(event);
        if (!input)
            return nullptr;
        input->mConsumed = consumed;
        if (input->mSignal == FocusGained)
            mCaptureFocused = true;
        else if (input->mSignal == FocusLost)
            mCaptureFocused = false;
        if (!mCaptureFocused && input->mPhase && (input->mDevice == Controller || input->mDevice == Sensor))
            return nullptr;
        // SDL owns the text pointers only until the next event pump. CLIENT dispatches later.
        if (event.type == SDL_EVENT_TEXT_INPUT)
        {
            input->mText = inputNameOr(event.text.text, "");
            input->mRaw.text.text = nullptr;
        }
        else if (event.type == SDL_EVENT_TEXT_EDITING)
        {
            input->mText = inputNameOr(event.edit.text, "");
            input->mRaw.edit.text = nullptr;
        }
        else if (event.type == SDL_EVENT_GAMEPAD_REMAPPED)
        {
            if (auto* controller = SDL_GetGamepadFromID(event.gdevice.which))
                input->mText = inputNameOr(SDL_GetGamepadName(controller), "Gamepad");
        }
        else if (event.type == SDL_EVENT_SENSOR_UPDATE)
        {
            if (auto* sensor = SDL_GetSensorFromID(event.sensor.which))
            {
                input->mText = inputNameOr(SDL_GetSensorName(sensor), "Sensor");
                input->mSensorType = SDL_GetSensorType(sensor);
            }
        }
        mEvents.push_back(std::move(*input));
        return &mEvents.back();
    }

    PreferredInput UserInput::preferredInput() const
    {
        if (mLastDevice && mLastDevice->first == Controller)
            return PreferredInput::Gamepad;
        if (mLastDevice && mLastDevice->first == Touch)
            return PreferredInput::Touch;
        return PreferredInput::KeyboardAndMouse;
    }

    bool UserInput::gamepadEnabled() const
    {
        for (const auto& [key, name] : mDevices)
        {
            if (key.first == Controller)
                return true;
        }
        return false;
    }

    std::vector<InputEvent> UserInput::takeEvents()
    {
        return std::exchange(mEvents, {});
    }

    std::optional<bool> UserInput::apply(InputEvent& event)
    {
        const auto& raw = event.mRaw;
        switch (event.mSignal)
        {
            case FocusGained:
                mFocused = true;
                break;
            case FocusLost:
                mFocused = false;
                break;
            case PointerMove:
                mPointerX = static_cast<int>(raw.motion.x);
                mPointerY = static_cast<int>(raw.motion.y);
                break;
            case PointerDown:
            case PointerUp:
                mPointerX = static_cast<int>(raw.button.x);
                mPointerY = static_cast<int>(raw.button.y);
                break;
            case PointerWheel:
                mPointerX = static_cast<int>(raw.wheel.mouse_x);
                mPointerY = static_cast<int>(raw.wheel.mouse_y);
                break;
            default:
                break;
        }

        if (!event.mDevice)
            return false;
        const DeviceKey key{ *event.mDevice, event.mDeviceId };
        switch (event.mSignal)
        {
            case GamepadConnected:
                if (!mDevices.try_emplace(key, event.mText).second)
                    return {};
                break;
            case GamepadDisconnected:
            {
                auto removed = mDevices.extract(key);
                if (removed.empty())
                    return {};
                event.mText = std::move(removed.mapped());
                if (mLastDevice != key)
                    return false;
                mLastDevice.reset();
                return true;
            }
            case GamepadRemapped:
                if (!event.mText.empty())
                    mDevices[key] = event.mText;
                break;
            case TouchDown:
            case TouchMove:
            case TouchUp:
                if (event.mDeviceId != SDL_MOUSE_TOUCHID)
                    mDevices.try_emplace(key, "Touch");
                break;
            case SensorChanged:
                mDevices.try_emplace(key, event.mText.empty() ? "Sensor" : event.mText);
                break;
            default:
                break;
        }
        if (!event.mChangesLastDevice || mLastDevice == key)
            return false;
        mLastDevice = key;
        return true;
    }
}
