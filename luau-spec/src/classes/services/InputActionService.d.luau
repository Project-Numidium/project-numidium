export type InputActionService = {
    --- Application CLIENT. Use game-qualified action IDs. Bind using Key:<scancode name>,
    --- Mouse:<button number>, Button:<SDL gamepad name> or Axis:<positive SDL axis>.
    RegisterAction: ((self: InputActionService, id: string, keyboard: string, controller: string) -> ())?,
    GetActionBinding: ((self: InputActionService, id: string, set: InputSet) -> string)?,
    --- Persist an override; nil restores the registered default. Conflicts swap bindings.
    SetActionBinding: ((self: InputActionService, id: string, set: InputSet, token: string?) -> ())?,
    --- Current state of a bound action, independent of the device.
    IsPressed: (self: InputActionService, id: string) -> boolean,
    --- True during InputStep when a binding activated, including a press released in the same frame.
    WasPressed: (self: InputActionService, id: string) -> boolean,
    --- Signed for movement and look axes, otherwise between zero and one.
    GetValue: (self: InputActionService, id: string) -> number,
    BindingChanged: Signal<string, InputSet>,
    GetBindableActions: (self: InputActionService, set: InputSet) -> { InputAction },
    GetBinding: (self: InputActionService, id: string, set: InputSet) -> InputBinding?,
    BeginRebind: (self: InputActionService, id: string, set: InputSet) -> Rebind,
    ResetBindings: (self: InputActionService, set: InputSet) -> (),
    SaveBindings: (self: InputActionService) -> (),
}
