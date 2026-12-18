export type PlayerControlService = {
    --- Runs after device input and before camera adjustment and simulation.
    InputStep: Signal<ControlState>,
    --- Native single-player actions. A held spell uses a single press.
    RequestActions: (self: PlayerControlService, actions: ControlActions) -> (),
    --- Submit at most one request during InputStep.
    RequestMovement: (self: PlayerControlService, movement: MovementRequest) -> (),
}
