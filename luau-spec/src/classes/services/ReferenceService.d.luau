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
    --- Whether the owning cell is active, independent of the disabled flag.
    Active: boolean,
}

--- SERVER only. Resolving a placement does not stream its cell or issue a mutable object.
export type ReferenceService = {
    --- Accepts a world object ID or decimal placement ID. Pass the observing actor for player-specific visibility.
    Resolve: (self: ReferenceService, id: string, viewer: Actor?) -> ReferenceSnapshot?,
}
