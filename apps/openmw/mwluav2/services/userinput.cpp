#include "userinput.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include <SDL_gamecontroller.h>
#include <SDL_mouse.h>
#include <SDL_sensor.h>
#include <SDL_touch.h>
#include <SDL_video.h>

namespace LuaV2
{
    namespace
    {
        using enum InputSignal;
        using enum InputDevice;

        Uint32 eventWindow(const SDL_Event& event)
        {
            switch (event.type)
            {
                case SDL_KEYDOWN:
                case SDL_KEYUP:
                    return event.key.windowID;
                case SDL_TEXTINPUT:
                    return event.text.windowID;
                case SDL_TEXTEDITING:
                    return event.edit.windowID;
                case SDL_TEXTEDITING_EXT:
                    return event.editExt.windowID;
                case SDL_MOUSEBUTTONDOWN:
                case SDL_MOUSEBUTTONUP:
                    return event.button.windowID;
                case SDL_MOUSEMOTION:
                    return event.motion.windowID;
                case SDL_MOUSEWHEEL:
                    return event.wheel.windowID;
                case SDL_FINGERDOWN:
                case SDL_FINGERUP:
                case SDL_FINGERMOTION:
                    return event.tfinger.windowID;
                case SDL_WINDOWEVENT:
                    return event.window.windowID;
                default:
                    return 0;
            }
        }

        bool isTrigger(Uint8 axis)
        {
            return axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
        }

        std::optional<InputEvent> classify(const SDL_Event& event)
        {
            const auto make = [&](InputSignal signal, std::optional<InputDevice> device = {}, std::int64_t id = 0,
                                  std::optional<InputSignal> phase = {}, bool active = false) {
                return InputEvent{ event, signal, phase, device, id, {}, active };
            };
            switch (event.type)
            {
                case SDL_KEYDOWN:
                    if (event.key.repeat)
                        return make(KeyRepeated, Keyboard);
                    return make(KeyDown, Keyboard, 0, InputBegan, true);
                case SDL_KEYUP:
                    if (!event.key.repeat)
                        return make(KeyUp, Keyboard, 0, InputEnded);
                    return {};
                case SDL_TEXTINPUT:
                    return make(TextInput, Keyboard);
                case SDL_TEXTEDITING:
                case SDL_TEXTEDITING_EXT:
                    return make(CompositionChanged, Keyboard);
                case SDL_MOUSEBUTTONDOWN:
                    return make(
                        PointerDown, Pointer, event.button.which, InputBegan, event.button.which != SDL_TOUCH_MOUSEID);
                case SDL_MOUSEBUTTONUP:
                    return make(PointerUp, Pointer, event.button.which, InputEnded);
                case SDL_MOUSEMOTION:
                    return make(PointerMove, Pointer, event.motion.which, InputChanged,
                        event.motion.which != SDL_TOUCH_MOUSEID && (event.motion.xrel != 0 || event.motion.yrel != 0));
                case SDL_MOUSEWHEEL:
                    return make(PointerWheel, Pointer, event.wheel.which, InputChanged,
                        event.wheel.which != SDL_TOUCH_MOUSEID
                            && (event.wheel.preciseX != 0 || event.wheel.preciseY != 0));
                case SDL_FINGERDOWN:
                    return make(TouchDown, Touch, event.tfinger.touchId, InputBegan,
                        event.tfinger.touchId != SDL_MOUSE_TOUCHID);
                case SDL_FINGERUP:
                    return make(TouchUp, Touch, event.tfinger.touchId, InputEnded);
                case SDL_FINGERMOTION:
                    return make(TouchMove, Touch, event.tfinger.touchId, InputChanged,
                        event.tfinger.touchId != SDL_MOUSE_TOUCHID);
                case SDL_CONTROLLERDEVICEADDED:
                {
                    const auto id = SDL_JoystickGetDeviceInstanceID(event.cdevice.which);
                    if (id < 0)
                        return {};
                    auto result = make(GamepadConnected, Controller, id);
                    result.mText = inputNameOr(SDL_GameControllerNameForIndex(event.cdevice.which), "Gamepad");
                    return result;
                }
                case SDL_CONTROLLERDEVICEREMOVED:
                    return make(GamepadDisconnected, Controller, event.cdevice.which);
                case SDL_CONTROLLERDEVICEREMAPPED:
                    return make(GamepadRemapped, Controller, event.cdevice.which);
                case SDL_CONTROLLERBUTTONDOWN:
                    return make(GamepadButtonDown, Controller, event.cbutton.which, InputBegan, true);
                case SDL_CONTROLLERBUTTONUP:
                    return make(GamepadButtonUp, Controller, event.cbutton.which, InputEnded);
                case SDL_CONTROLLERAXISMOTION:
                    return make(GamepadAxisChanged, Controller, event.caxis.which, InputChanged,
                        std::abs(controllerAxisValue(event.caxis)) >= 0.2);
                case SDL_CONTROLLERTOUCHPADDOWN:
                    return make(GamepadTouchDown, Controller, event.ctouchpad.which, InputBegan, true);
                case SDL_CONTROLLERTOUCHPADUP:
                    return make(GamepadTouchUp, Controller, event.ctouchpad.which, InputEnded);
                case SDL_CONTROLLERTOUCHPADMOTION:
                    return make(GamepadTouchMove, Controller, event.ctouchpad.which, InputChanged, true);
                case SDL_CONTROLLERSENSORUPDATE:
                    return make(GamepadSensorChanged, Controller, event.csensor.which, InputChanged);
                case SDL_SENSORUPDATE:
                    return make(SensorChanged, Sensor, event.sensor.which, InputChanged);
                case SDL_WINDOWEVENT:
                    switch (event.window.event)
                    {
                        case SDL_WINDOWEVENT_ENTER:
                            return make(PointerEntered, Pointer);
                        case SDL_WINDOWEVENT_LEAVE:
                            return make(PointerLeft, Pointer);
                        case SDL_WINDOWEVENT_FOCUS_GAINED:
                            return make(FocusGained);
                        case SDL_WINDOWEVENT_FOCUS_LOST:
                            return make(FocusLost);
                        default:
                            return {};
                    }
                default:
                    return {};
            }
        }

    }

    const char* inputNameOr(const char* name, const char* fallback)
    {
        return name && *name ? name : fallback;
    }

    double controllerAxisValue(const SDL_ControllerAxisEvent& axis)
    {
        if (isTrigger(axis.axis))
            return std::max(0, static_cast<int>(axis.value)) / 32767.0;
        return axis.value / (axis.value < 0 ? 32768.0 : 32767.0);
    }

    void UserInput::initialize(SDL_Window* window)
    {
        mWindowId = SDL_GetWindowID(window);
        mFocused = mCaptureFocused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
        SDL_GetMouseState(&mPointerX, &mPointerY);
        mDevices[{ Keyboard, 0 }] = "Keyboard";
        mDevices[{ Pointer, 0 }] = "Mouse";
        for (int index = 0, count = SDL_NumJoysticks(); index < count; ++index)
        {
            if (!SDL_IsGameController(index))
                continue;
            const auto id = SDL_JoystickGetDeviceInstanceID(index);
            if (id >= 0)
                mDevices[{ Controller, id }] = inputNameOr(SDL_GameControllerNameForIndex(index), "Gamepad");
        }
        for (int index = 0, count = SDL_GetNumTouchDevices(); index < count; ++index)
        {
            const auto id = SDL_GetTouchDevice(index);
            if (id != 0 && id != SDL_MOUSE_TOUCHID)
                mDevices[{ Touch, id }] = inputNameOr(SDL_GetTouchName(index), "Touch");
        }
        for (int index = 0, count = SDL_NumSensors(); index < count; ++index)
        {
            const auto id = SDL_SensorGetDeviceInstanceID(index);
            if (id >= 0)
                mDevices[{ Sensor, id }] = inputNameOr(SDL_SensorGetDeviceName(index), "Sensor");
        }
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
        if (event.type == SDL_TEXTEDITING_EXT)
        {
            if (event.editExt.text)
                input->mText = event.editExt.text;
            input->mRaw.editExt.text = nullptr;
        }
        else if (event.type == SDL_CONTROLLERDEVICEREMAPPED)
        {
            if (auto* controller = SDL_GameControllerFromInstanceID(event.cdevice.which))
                input->mText = inputNameOr(SDL_GameControllerName(controller), "Gamepad");
        }
        else if (event.type == SDL_SENSORUPDATE)
        {
            if (auto* sensor = SDL_SensorFromInstanceID(event.sensor.which))
            {
                input->mText = inputNameOr(SDL_SensorGetName(sensor), "Sensor");
                input->mSensorType = SDL_SensorGetType(sensor);
            }
        }
        mEvents.push_back(std::move(*input));
        return &mEvents.back();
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
                mPointerX = raw.motion.x;
                mPointerY = raw.motion.y;
                break;
            case PointerDown:
            case PointerUp:
                mPointerX = raw.button.x;
                mPointerY = raw.button.y;
                break;
            case PointerWheel:
                mPointerX = raw.wheel.mouseX;
                mPointerY = raw.wheel.mouseY;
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
