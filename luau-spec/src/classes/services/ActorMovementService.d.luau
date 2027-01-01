--- SERVER only.
export type ActorMovementService = {
    --- SERVER. Step a non-player actor through collision with local velocity (right, forward, up), preserving yaw.
    MoveRelative: (self: ActorMovementService, actor: Actor, velocity: Vector3, deltaSeconds: number) -> boolean?,
    --- Smoothly turn a simulated NPC or creature in place. Returns remaining yaw in radians, or nil if unavailable.
    TurnTowards: (self: ActorMovementService, actor: Actor, position: Vector3, deltaSeconds: number, movementSpeed: number) -> number?,
    --- SERVER. Accepted airborne motion including takeoff and landing. Actor, signed vertical displacement
    --- (excluding placement and collision recovery), grounded before, grounded after, upward launch,
    --- and the accepted physics step duration in seconds (independent of render and server tick rates).
    --- Sliding along a steep surface retains ground contact.
    AirborneStep: Signal<Actor, number, boolean, boolean, boolean, number>,
}
