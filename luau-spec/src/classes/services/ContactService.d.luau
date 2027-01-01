--- SERVER only.
export type ContactService = {
    --- SERVER. Actors overlapping the placement's non-solid sensor geometry.
    GetActorsInTrigger: (self: ContactService, object: WorldObject) -> {Actor},
    --- SERVER. Grounded actors supported by this placement's collision geometry.
    GetActorsStandingOn: (self: ContactService, object: WorldObject) -> {Actor},
    --- SERVER. Actors whose movement cylinders touch this placement's collision geometry.
    GetActorsTouching: (self: ContactService, object: WorldObject) -> {Actor},
}
