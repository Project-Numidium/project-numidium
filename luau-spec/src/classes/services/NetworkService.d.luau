--- Available to menu scripts in builds with networking enabled.
export type NetworkService = {
    --- Start a local server with the game's ordered content and connect this client to it.
    --- The current world loader requires a TES3 interior with an eligible swinging door.
    --- Omit worldId to create a new world. Pass a saved UUID to resume it with matching content and cell.
    --- Pass true for chooseCharacter to wait for CharactersReady instead of resuming the default or creating Player.
    Host: (self: NetworkService, port: number, cell: string, worldId: string?, chooseCharacter: boolean?) -> (),
    --- Return the current world's UUID after admission, or nil while disconnected or connecting.
    GetWorldId: (self: NetworkService) -> string?,
    --- Connect to a matching server on localhost or 127.0.0.1.
    --- Pass true for chooseCharacter to choose or create a character before admission.
    Join: (self: NetworkService, address: string, port: number, chooseCharacter: boolean?) -> (),
    --- Read-only list for this account and world during selection. The last played character comes first.
    GetCharacters: (self: NetworkService) -> { NetworkCharacter },
    --- Request admission with a character from the list.
    SelectCharacter: (self: NetworkService, id: string) -> (),
    --- Request a new character and play it. Names are unique per account in this world, up to 64 UTF-8 bytes.
    CreateCharacter: (self: NetworkService, name: string) -> (),
    --- Return the current character's UUID after admission, or nil.
    GetCharacterId: (self: NetworkService) -> string?,
    --- Cancel a pending connection or disconnect and stop any embedded server.
    Disconnect: (self: NetworkService) -> (),
    IsConnecting: (self: NetworkService) -> boolean,
    IsConnected: (self: NetworkService) -> boolean,
    IsHosting: (self: NetworkService) -> boolean,
    --- Manual selection only. Choose or create a character within two minutes, even when the list is empty.
    CharactersReady: Signal<>,
    --- Selection failed. Retry with a listed character or a different name. Each account can have 16 characters per world.
    CharacterRejected: Signal<>,
    --- Fired after the server assigns a character and actor.
    Connected: Signal<>,
    --- Fired when preparation or admission fails.
    ConnectionFailed: Signal<string>,
    --- Fired after a requested disconnect, cancellation, or loss of the connection.
    Disconnected: Signal<string>,
}
