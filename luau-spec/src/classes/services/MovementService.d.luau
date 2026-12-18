export type MovementService = {
    --- SERVER validators run in registration order. The first rejection or error stops the request.
    --- The simulation supplies the actor. Validators cannot mutate world objects.
    RegisterValidator: ((self: MovementService, validator: (actorId: string, movement: MovementRequest) -> boolean) -> ())?,
    --- CLIENT only. Request one input step for the assigned actor. True means queued, not committed.
    Request: ((self: MovementService, movement: MovementRequest) -> boolean)?,
}
