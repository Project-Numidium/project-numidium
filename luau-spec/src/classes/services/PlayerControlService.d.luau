export type PlayerControlService = {
    --- World CLIENT. The live world reference under the activation ray, independent of UI mode.
    GetFocusObject: (self: PlayerControlService) -> WorldObject?,
    --- Fires when the reference changes, including nil when focus clears.
    FocusChanged: Signal<WorldObject?>,
    --- Runs after device input and before camera adjustment and simulation.
    InputStep: Signal<ControlState>,
    --- Native single-player actions. A held spell uses a single press.
    RequestActions: (self: PlayerControlService, actions: ControlActions) -> (),
    --- Submit at most one request during InputStep.
    RequestMovement: (self: PlayerControlService, movement: MovementRequest) -> (),
}
