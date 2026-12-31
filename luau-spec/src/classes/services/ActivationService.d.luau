export type ActivationService = {
    --- SERVER only. Run the game's activation script after reach validation. True consumes the action.
    RegisterScriptHandler: ((self: ActivationService, handler: (actorId: string, targetId: string) -> boolean) -> ())?,
    --- SERVER only. Handlers run in registration order. Return nil to continue to the next rule.
    --- Standard delegates to the game rule. Explicit actions must be valid for the target.
    --- Handled consumes the activation without a default action. Errors reject it.
    RegisterHandler: ((self: ActivationService, handler: (ActivationContext) -> ("Reject" | "Handled" | "Standard" | "Open" | "Close" | "Travel" | "Interact")?) -> ())?,
    --- Session CLIENT and replica world UI share one request slot per frame.
    --- The server checks the optional world-space hit against the current target and reach.
    --- True means queued. Listen to Resolved for the authoritative decision.
    Request: ((self: ActivationService, targetId: string, hitPosition: Vector3?) -> boolean)?,
    --- Travelling CLIENT only. Fires after approval, before loading the destination.
    --- The target is still in the source cell. Listen to Activated for successful completion.
    TravelStarting: Signal<WorldObject>?,
    --- Successful activations on SERVER and observing CLIENTs. Initial state and restores are silent.
    Activated: Signal<ActivationEvent>,
    --- CLIENT only. Reports the outcome to the initiating player.
    Resolved: Signal<ActivationResult>?,
}
