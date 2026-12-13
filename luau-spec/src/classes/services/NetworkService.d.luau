--- Available to menu scripts in builds with networking enabled.
export type NetworkService = {
    --- Start a local server with the game's ordered content and connect this client to it.
    --- The current world loader requires a TES3 interior with an eligible swinging door.
    --- Omit worldId to create a new world. Pass a saved UUID to resume it with matching content and cell.
    Host: (self: NetworkService, port: number, cell: string, worldId: string?) -> (),
    --- Return the current world's UUID after admission, or nil while disconnected or connecting.
    GetWorldId: (self: NetworkService) -> string?,
    --- Connect to a matching server on localhost or 127.0.0.1.
    Join: (self: NetworkService, address: string, port: number) -> (),
    --- Cancel a pending connection or disconnect and stop any embedded server.
    Disconnect: (self: NetworkService) -> (),
    IsConnecting: (self: NetworkService) -> boolean,
    IsConnected: (self: NetworkService) -> boolean,
    IsHosting: (self: NetworkService) -> boolean,
    --- Fired once the server accepts the version and content fingerprint.
    Connected: Signal<>,
    --- Fired when preparation or admission fails.
    ConnectionFailed: Signal<string>,
    --- Fired after a requested disconnect, cancellation, or loss of the connection.
    Disconnected: Signal<string>,
}
