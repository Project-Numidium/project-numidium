export type InputSet = "KeyboardMouse" | "Controller"

export type InputAction = { Id: string, DisplayName: string }

export type InputBinding = { Kind: string, Code: number, DisplayName: string }

export type Rebind = { Finished: Signal<"Applied" | "Cancelled">, Cancel: (self: Rebind) -> () }

export type InputActionService = {
    BindingChanged: Signal<string, InputSet>,
    GetBindableActions: (self: InputActionService, set: InputSet) -> { InputAction },
    GetBinding: (self: InputActionService, id: string, set: InputSet) -> InputBinding?,
    BeginRebind: (self: InputActionService, id: string, set: InputSet) -> Rebind,
    ResetBindings: (self: InputActionService, set: InputSet) -> (),
    SaveBindings: (self: InputActionService) -> (),
}
