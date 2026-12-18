--- SERVER controls which characters receive each world object. CLIENT can only get remote events.
export type ReplicationService = {
    --- Owner and Custom also require spatial relevance. Global bypasses distance.
    SetScope: (self: ReplicationService, object: Object, scope: ReplicationScope) -> (),
    SetOwner: (self: ReplicationService, object: Object, player: Player?) -> (),
    --- Restrict the audience to these characters. Passing nil restores the default scope.
    SetAudience: (self: ReplicationService, object: Object, players: {Player}?) -> (),
    --- Override audience membership for one character. Pass nil to remove the override.
    SetVisibleTo: (self: ReplicationService, object: Object, player: Player, allowed: boolean?) -> (),
    --- Further restrict the audience. Reattach after loading the world. The rule must be read-only.
    SetVisibilityRule: (self: ReplicationService, object: Object, rule: ((Player) -> boolean)?) -> (),
    --- Invalidate cached decisions when state outside the object or viewer changes.
    RefreshVisibility: (self: ReplicationService, object: Object) -> (),
    SetInstance: (self: ReplicationService, object: Object, id: string?) -> (),
    GetInstance: (self: ReplicationService, object: Object) -> string?,
    --- Replace an NPC or creature for one character with a separately spawned actor.
    --- Passing nil restores the original and keeps the previous variant on the server.
    SetVariant: (self: ReplicationService, original: WorldObject, player: Player, replacement: WorldObject?) -> (),
    --- Returns the saved assignment even when the replacement's cell is unloaded.
    GetVariantId: (self: ReplicationService, original: WorldObject, player: Player) -> string?,
    CanInteract: (self: ReplicationService, first: Object, second: Object) -> boolean,
    CreateEvent: (self: ReplicationService, name: string) -> RemoteEvent,
    GetEvent: (self: ReplicationService, name: string) -> RemoteEvent,
}
