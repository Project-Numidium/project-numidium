#include "userinputservice.hpp"

#include "../../bindingcontext.hpp"
#include "../../enums/enums.hpp"

#include <array>

#include <SDL_gamecontroller.h>
#include <SDL_mouse.h>
#include <SDL_touch.h>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    using Screen = UiRuntime::Screen;

    namespace
    {
        constexpr std::array inputSignalNames{
            "InputBegan",
            "InputChanged",
            "InputEnded",
            "KeyDown",
            "KeyUp",
            "KeyRepeated",
            "TextInput",
            "CompositionChanged",
            "PointerDown",
            "PointerUp",
            "PointerMove",
            "PointerWheel",
            "PointerEntered",
            "PointerLeft",
            "TouchDown",
            "TouchUp",
            "TouchMove",
            "GamepadConnected",
            "GamepadDisconnected",
            "GamepadRemapped",
            "GamepadButtonDown",
            "GamepadButtonUp",
            "GamepadAxisChanged",
            "GamepadTouchDown",
            "GamepadTouchUp",
            "GamepadTouchMove",
            "GamepadSensorChanged",
            "SensorChanged",
            "FocusGained",
            "FocusLost",
            "LastInputDeviceChanged",
        };

        static_assert(inputSignalNames.size() == static_cast<std::size_t>(InputSignal::Count));

        int getConnectedDevices(lua_State* lua);
        int getLastInputDevice(lua_State* lua);
        int getPointerPosition(lua_State* lua);
        int isWindowFocused(lua_State* lua);
    }

    void registerUserInputService(lua_State* lua, const std::shared_ptr<Screen>& screen, UserInput& input)
    {
        auto& signals = getBindingContext(*screen).mInputSignals;
        lua_newtable(lua);
        for (std::size_t index = 0; index < inputSignalNames.size(); ++index)
        {
            auto& signal = signals[index];
            signal = std::make_shared<Signal>();
            pushUserdata(lua, signalType, SignalHandle{ screen, signal });
            lua_setfield(lua, -2, inputSignalNames[index]);
        }

        lua_pushlightuserdata(lua, &input);
        setFunction<getConnectedDevices>(lua, "GetConnectedDevices", 1);
        lua_pushlightuserdata(lua, &input);
        setFunction<getLastInputDevice>(lua, "GetLastInputDevice", 1);
        lua_pushlightuserdata(lua, &input);
        setFunction<getPointerPosition>(lua, "GetPointerPosition", 1);
        lua_pushlightuserdata(lua, &input);
        setFunction<isWindowFocused>(lua, "IsWindowFocused", 1);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "UserInputService");
    }

    namespace
    {
        const char* sensorName(int type)
        {
            switch (type)
            {
                case SDL_SENSOR_ACCEL:
                    return "Accelerometer";
                case SDL_SENSOR_GYRO:
                    return "Gyroscope";
                case SDL_SENSOR_ACCEL_L:
                    return "LeftAccelerometer";
                case SDL_SENSOR_GYRO_L:
                    return "LeftGyroscope";
                case SDL_SENSOR_ACCEL_R:
                    return "RightAccelerometer";
                case SDL_SENSOR_GYRO_R:
                    return "RightGyroscope";
                default:
                    return "Unknown";
            }
        }

        void setString(lua_State* lua, const char* field, std::string_view value)
        {
            pushString(lua, value);
            lua_setfield(lua, -2, field);
        }

        void setNumber(lua_State* lua, const char* field, double value)
        {
            lua_pushnumber(lua, value);
            lua_setfield(lua, -2, field);
        }

        void setBool(lua_State* lua, const char* field, bool value)
        {
            lua_pushboolean(lua, value);
            lua_setfield(lua, -2, field);
        }

        void setPosition(lua_State* lua, double x, double y)
        {
            setNumber(lua, "X", x);
            setNumber(lua, "Y", y);
        }

        void setDelta(lua_State* lua, double x, double y)
        {
            setNumber(lua, "DeltaX", x);
            setNumber(lua, "DeltaY", y);
        }

        void setButton(lua_State* lua, Uint8 button, const char* name)
        {
            setNumber(lua, "Button", button);
            setString(lua, "ButtonName", inputNameOr(name, "Unknown"));
        }

        const char* pointerButtonName(Uint8 button)
        {
            switch (button)
            {
                case SDL_BUTTON_LEFT:
                    return "Left";
                case SDL_BUTTON_MIDDLE:
                    return "Middle";
                case SDL_BUTTON_RIGHT:
                    return "Right";
                case SDL_BUTTON_X1:
                    return "X1";
                case SDL_BUTTON_X2:
                    return "X2";
                default:
                    return "Unknown";
            }
        }

        void setSensor(lua_State* lua, int type, const float* data)
        {
            setString(lua, "Sensor", sensorName(type));
            setPosition(lua, data[0], data[1]);
            setNumber(lua, "Z", data[2]);
        }

        const UserInput& getInput(lua_State* lua)
        {
            return *static_cast<const UserInput*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        int getConnectedDevices(lua_State* lua)
        {
            const auto& devices = getInput(lua).devices();
            lua_createtable(lua, static_cast<int>(devices.size()), 0);
            int index = 0;
            for (const auto& [key, name] : devices)
            {
                lua_createtable(lua, 0, 3);
                pushInputDevice(lua, key.first);
                lua_setfield(lua, -2, "Type");
                setString(lua, "Id", std::to_string(key.second));
                setString(lua, "Name", name);
                lua_setreadonly(lua, -1, true);
                lua_rawseti(lua, -2, ++index);
            }
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        int getLastInputDevice(lua_State* lua)
        {
            return pushLastDevice(lua, getInput(lua));
        }

        int getPointerPosition(lua_State* lua)
        {
            const auto [x, y] = getInput(lua).pointerPosition();
            lua_pushinteger(lua, x);
            lua_pushinteger(lua, y);
            return 2;
        }

        int isWindowFocused(lua_State* lua)
        {
            lua_pushboolean(lua, getInput(lua).isFocused());
            return 1;
        }
    }

    int pushLastDevice(lua_State* lua, const UserInput& input)
    {
        const auto& device = input.lastDevice();
        if (!device)
        {
            lua_pushnil(lua);
            lua_pushnil(lua);
        }
        else
        {
            pushInputDevice(lua, device->first);
            pushString(lua, std::to_string(device->second));
        }
        return 2;
    }

    void pushInputEvent(lua_State* lua, const InputEvent& event)
    {
        pushInputEvent(lua, event, {}, {});
    }

    void pushInputEvent(lua_State* lua, const InputEvent& event, const std::optional<InputCoordinates>& coordinates,
        std::string_view kind)
    {
        const auto& raw = event.mRaw;
        lua_createtable(lua, 0, 12);
        setString(lua, "Kind", kind.empty() ? inputSignalNames[static_cast<std::size_t>(event.mSignal)] : kind);
        setNumber(lua, "Timestamp", raw.common.timestamp / 1000.0);
        if (event.mDevice)
        {
            pushInputDevice(lua, *event.mDevice);
            lua_setfield(lua, -2, "Device");
            setString(lua, "DeviceId", std::to_string(event.mDeviceId));
        }
        switch (raw.type)
        {
            case SDL_KEYDOWN:
            case SDL_KEYUP:
            {
                const auto& key = raw.key.keysym;
                setNumber(lua, "ScanCode", key.scancode);
                setNumber(lua, "KeyCode", key.sym);
                setString(lua, "ScanCodeName", inputNameOr(SDL_GetScancodeName(key.scancode), "Unknown"));
                setString(lua, "KeyName", inputNameOr(SDL_GetKeyName(key.sym), "Unknown"));
                setBool(lua, "IsRepeat", raw.key.repeat != 0);
                setBool(lua, "Shift", (key.mod & KMOD_SHIFT) != 0);
                setBool(lua, "Control", (key.mod & KMOD_CTRL) != 0);
                setBool(lua, "Alt", (key.mod & KMOD_ALT) != 0);
                setBool(lua, "Super", (key.mod & KMOD_GUI) != 0);
                break;
            }
            case SDL_TEXTINPUT:
                setString(lua, "Text", raw.text.text);
                break;
            case SDL_TEXTEDITING:
                setString(lua, "Text", raw.edit.text);
                setNumber(lua, "Start", raw.edit.start);
                setNumber(lua, "Length", raw.edit.length);
                break;
            case SDL_TEXTEDITING_EXT:
                setString(lua, "Text", event.mText);
                setNumber(lua, "Start", raw.editExt.start);
                setNumber(lua, "Length", raw.editExt.length);
                break;
            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
                setPosition(lua, raw.button.x, raw.button.y);
                setButton(lua, raw.button.button, pointerButtonName(raw.button.button));
                setNumber(lua, "Clicks", raw.button.clicks);
                setBool(lua, "Emulated", raw.button.which == SDL_TOUCH_MOUSEID);
                break;
            case SDL_MOUSEMOTION:
                setPosition(lua, raw.motion.x, raw.motion.y);
                setDelta(lua, raw.motion.xrel, raw.motion.yrel);
                setBool(lua, "Emulated", raw.motion.which == SDL_TOUCH_MOUSEID);
                break;
            case SDL_MOUSEWHEEL:
            {
                const float direction = raw.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
                setPosition(lua, raw.wheel.mouseX, raw.wheel.mouseY);
                setDelta(lua, raw.wheel.preciseX * direction, raw.wheel.preciseY * direction);
                setBool(lua, "Emulated", raw.wheel.which == SDL_TOUCH_MOUSEID);
                break;
            }
            case SDL_FINGERDOWN:
            case SDL_FINGERUP:
            case SDL_FINGERMOTION:
                setString(lua, "FingerId", std::to_string(raw.tfinger.fingerId));
                setPosition(lua, raw.tfinger.x, raw.tfinger.y);
                setDelta(lua, raw.tfinger.dx, raw.tfinger.dy);
                setNumber(lua, "Pressure", raw.tfinger.pressure);
                setBool(lua, "Emulated", raw.tfinger.touchId == SDL_MOUSE_TOUCHID);
                break;
            case SDL_CONTROLLERDEVICEADDED:
            case SDL_CONTROLLERDEVICEREMOVED:
            case SDL_CONTROLLERDEVICEREMAPPED:
                setString(lua, "Name", event.mText);
                break;
            case SDL_CONTROLLERBUTTONDOWN:
            case SDL_CONTROLLERBUTTONUP:
                setButton(lua, raw.cbutton.button,
                    SDL_GameControllerGetStringForButton(static_cast<SDL_GameControllerButton>(raw.cbutton.button)));
                break;
            case SDL_CONTROLLERAXISMOTION:
                setNumber(lua, "Axis", raw.caxis.axis);
                setString(lua, "AxisName",
                    inputNameOr(SDL_GameControllerGetStringForAxis(static_cast<SDL_GameControllerAxis>(raw.caxis.axis)),
                        "Unknown"));
                setNumber(lua, "Value", controllerAxisValue(raw.caxis));
                break;
            case SDL_CONTROLLERTOUCHPADDOWN:
            case SDL_CONTROLLERTOUCHPADUP:
            case SDL_CONTROLLERTOUCHPADMOTION:
                setNumber(lua, "Touchpad", raw.ctouchpad.touchpad);
                setNumber(lua, "FingerId", raw.ctouchpad.finger);
                setPosition(lua, raw.ctouchpad.x, raw.ctouchpad.y);
                setNumber(lua, "Pressure", raw.ctouchpad.pressure);
                break;
            case SDL_CONTROLLERSENSORUPDATE:
                setSensor(lua, raw.csensor.sensor, raw.csensor.data);
                break;
            case SDL_SENSORUPDATE:
                setSensor(lua, event.mSensorType, raw.sensor.data);
                break;
            default:
                break;
        }
        if (coordinates)
        {
            setNumber(lua, "UiX", coordinates->mUiX);
            setNumber(lua, "UiY", coordinates->mUiY);
            setNumber(lua, "LocalX", coordinates->mLocalX);
            setNumber(lua, "LocalY", coordinates->mLocalY);
        }
        lua_setreadonly(lua, -1, true);
    }
}
