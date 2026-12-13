# Lua API v2 widget input

Every v2 widget, including containers and `UI.Root`, exposes disconnectable signals. Call `widget.PointerDown:Connect(callback)` to listen on that widget. The connection keeps the same lifetime rules as `Activated`. A widget opts into pointer and touch hit testing while it has a listener for those inputs. Buttons also retain their built-in interactions.

```lua
local connection = frame.PointerDown:Connect(function(event)
    if event.ButtonName == "Left" then
        print(event.LocalX, event.LocalY)
    end
end)
```

| Signals | Delivery |
| --- | --- |
| `InputBegan`, `InputChanged`, `InputEnded` | Combined pointer, touch, keyboard and gamepad input directed to the widget. |
| `PointerDown`, `PointerUp`, `PointerMove`, `PointerWheel`, `PointerWheelForward`, `PointerWheelBackward` | MyGUI picks the topmost eligible widget. A button press captures movement and release for its widget, even after leaving its bounds. |
| `PointerEnter`, `PointerLeave` | Follow the current hit target and its ancestors, including changes caused by layout. |
| `TouchDown`, `TouchMove`, `TouchUp`, `TouchTap` | Each contact stays with the widget that received the press. A tap ends over that widget within 350 ms and stays within eight UI pixels of the press. |
| `InputCancelled` | Ends a pointer or touch capture when the window loses focus or the widget can no longer receive input. The event identifies the original button or contact. |
| `KeyDown`, `KeyUp`, `KeyRepeated`, `TextInput`, `CompositionChanged`, `GamepadButtonDown`, `GamepadButtonUp`, `GamepadAxisChanged` | Follow the current MyGUI selection. Set `Selectable = true` on a custom widget and call `Focus()` to select it. |
| `SelectionGained`, `SelectionLost` | MyGUI selection transitions, with no callback arguments. Buttons are selectable by default. |

Input callbacks receive the same read-only event fields as the [UserInputService](lua-v2-user-input.md). Positional events also include `UiX` and `UiY` in viewport pixels and `LocalX` and `LocalY` in the receiving widget's coordinates. Coordinates can lie outside the widget during capture. The callbacks run before that frame's `RunService.PreRender`.

Raw touch signals can serve as the starting point for gesture recognition. The widget API currently recognizes taps.
