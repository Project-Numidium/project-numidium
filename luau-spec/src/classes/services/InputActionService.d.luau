export type InputActionService = {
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
