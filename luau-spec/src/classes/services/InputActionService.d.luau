export type InputActionService = {
    BindingChanged: Signal<string, InputSet>,
    GetBindableActions: (self: InputActionService, set: InputSet) -> { InputAction },
    GetBinding: (self: InputActionService, id: string, set: InputSet) -> InputBinding?,
    BeginRebind: (self: InputActionService, id: string, set: InputSet) -> Rebind,
    ResetBindings: (self: InputActionService, set: InputSet) -> (),
    SaveBindings: (self: InputActionService) -> (),
}
