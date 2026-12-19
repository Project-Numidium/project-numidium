# Lua API v2 UserInputService

`Numidium.Services.UserInputService` is available to v2 menu and player scripts. Use `signal:Connect(fn)` and `connection:Disconnect()` as with UI signals. Events arrive in SDL order before `RunService.PreRender`. With the main menu open, input callbacks go to menu scripts. During gameplay, menu and player listeners can observe input. These listeners cannot consume engine input.

```lua
local input = Numidium.Services.UserInputService
local connection = input.PointerDown:Connect(function(event)
    if event.ButtonName == "Left" and not event.Emulated then
        print(event.X, event.Y)
    end
end)
```

| Input | Signals | Event fields |
| --- | --- | --- |
| Keyboard | `KeyDown`, `KeyUp`, `KeyRepeated` | `KeyCode`, `KeyName`, `ScanCode`, `ScanCodeName`, `IsRepeat`, `Shift`, `Control`, `Alt`, `Super` |
| Text and IME | `TextInput`, `CompositionChanged` | `Text`. Composition also provides `Start` and `Length` from SDL. |
| Pointer | `PointerDown`, `PointerUp`, `PointerMove`, `PointerWheel`, `PointerEntered`, `PointerLeft` | Motion, wheel, and button events carry window-relative `X` and `Y` in SDL window pixels, and `Emulated` for touch-generated mouse input. Motion and scroll carry `DeltaX` and `DeltaY`. Buttons carry `Button`, `ButtonName`, and `Clicks`. |
| Touch | `TouchDown`, `TouchUp`, `TouchMove` | `FingerId`, normalized `X`, `Y`, `DeltaX`, `DeltaY`, `Pressure`, and `Emulated` for mouse-generated touch input. |
| Gamepad | `GamepadConnected`, `GamepadDisconnected`, `GamepadRemapped`, `GamepadButtonDown`, `GamepadButtonUp`, `GamepadAxisChanged` | Connection events include `Name`. Buttons have `Button` and `ButtonName`. Axes have `Axis`, `AxisName`, and `Value` from −1 to 1, or 0 to 1 for triggers. |
| Gamepad touchpads | `GamepadTouchDown`, `GamepadTouchUp`, `GamepadTouchMove` | `Touchpad`, `FingerId`, and normalized `X`, `Y`, and `Pressure`. |
| Sensors | `SensorChanged`, `GamepadSensorChanged` | `Sensor` and three raw SDL readings `X`, `Y`, and `Z`. |
| Window | `FocusGained`, `FocusLost` | Use `FocusLost` to cancel interactions such as a drag. |

`InputBegan`, `InputChanged`, and `InputEnded` combine input from the device families. For example, `PointerDown` also emits `InputBegan`. Window, device lifecycle, key repeat, and text events have their own signals. Event records are read-only and include `Kind` (the specific signal name), `Timestamp` (SDL seconds), and, for device events, `Device` and `DeviceId`. Device IDs are strings, scoped to their device type, and valid for the current connection. Touch finger IDs are strings too.

`GetConnectedDevices()` returns read-only records with `Id`, `Name`, and `Type` from `Numidium.Enum.InputDevice`. SDL3 provides logical keyboard and pointer entries, individually identified mapped gamepads, and touch devices and sensors where SDL reports them. Gamepads use the `Controller` enum entry. Their optional `GamepadType` field identifies the SDL gamepad family. `ButtonName` keeps the positional button name. `ButtonLabel` provides the printed face-button label when SDL knows it.

`GamepadEnabled` reports whether a mapped controller is connected. `PreferredInput` and `PreferredInputChanged` use `Numidium.Enum.PreferredInput` to distinguish `KeyboardAndMouse`, `Gamepad` and `Touch`. Connecting a controller alone leaves the preference unchanged. `GetLastInputDevice()` returns the most recently used device type and ID, initially `nil, nil`. `LastInputDeviceChanged` passes the same two values. Pointer emulation, key repeats, sensors, and gamepad axis values below 0.2 do not change the last device. `GetPointerPosition()` returns the latest SDL window position as two numbers. `IsWindowFocused()` reports the focus state.

SDL text input and IME events depend on the active text input session. Sensor signals are available when SDL delivers samples for enabled hardware. VR will need a separate input provider.
