--- World event with up to eight booleans, finite numbers, strings or replicated object references.
export type RemoteEvent = {
    --- SERVER receives the authenticated sender before the arguments. Validate requests before applying them.
    OnServerEvent: Signal<(Player, ...any)>,
    FireClient: (self: RemoteEvent, player: Player, ...any) -> (),
    FireAllClients: (self: RemoteEvent, ...any) -> (),
    --- CLIENT only.
    OnClientEvent: Signal<...any>,
    FireServer: (self: RemoteEvent, ...any) -> (),
}
