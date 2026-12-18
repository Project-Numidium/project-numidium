export type ActivationService = {
    --- SERVER only. Handlers run in registration order. Return nil to continue to the next rule.
    --- Standard delegates to the game rule. Explicit actions must be valid for the target.
    --- Handled consumes the activation without a default action. Errors reject it.
    RegisterHandler: ((self: ActivationService, handler: (ActivationContext) -> ("Reject" | "Handled" | "Standard" | "Open" | "Close" | "Travel" | "Interact")?) -> ())?,
    --- CLIENT only. Queue one target ID per frame. True means queued. Listen to Resolved for the decision.
    Request: ((self: ActivationService, targetId: string) -> boolean)?,
    --- Travelling CLIENT only. Fires after approval, before loading the destination.
    --- The target is still in the source cell. Listen to Activated for successful completion.
    TravelStarting: Signal<WorldObject>?,
    --- Successful activations on SERVER and observing CLIENTs. Initial state and restores are silent.
    Activated: Signal<ActivationEvent>,
    --- CLIENT only. Reports the outcome to the initiating player.
    Resolved: Signal<ActivationResult>?,
}
