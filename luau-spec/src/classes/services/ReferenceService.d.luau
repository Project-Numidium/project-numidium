--- Immutable server-side spatial values at the time of the query.
export type ReferenceSnapshot = {
    Id: string,
    RecordId: string,
    CellId: string,
    --- Coordinates are comparable only when both snapshots share this identifier.
    SpaceId: string,
    Position: Vector3,
    Rotation: Vector3,
    Disabled: boolean,
    --- Actor life state is independent of whether the placement is enabled or loaded.
    Dead: boolean?,
    Health: number?,
    --- Whether the owning cell is active, independent of the disabled flag.
    Active: boolean,
}

--- SERVER only. Resolving a placement does not stream its cell or issue a mutable object.
export type ReferenceService = {
    --- Persist a placement's enabled state without streaming its cell. Returns false for unknown,
    --- inaccessible or parent-controlled placements. Pass the observing actor for scoped requests.
    SetEnabled: (self: ReferenceService, id: string, enabled: boolean, viewer: Actor?) -> boolean,
    --- Set a placed actor's life state and stop combat. Dead actors require zero health.
    --- A recovery deadline marks a living actor as knocked down. The game supplies the clock.
    SetActorLife: (self: ReferenceService, id: string, dead: boolean, health: number, recoverAt: number?, viewer: Actor?) -> boolean,
    --- Accepts a world object ID or decimal placement ID. Pass the observing actor for player-specific visibility.
    Resolve: (self: ReferenceService, id: string, viewer: Actor?) -> ReferenceSnapshot?,
}
