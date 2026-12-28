--- Available to menu scripts in builds with networking enabled.
--- Host and Join require the current single-player game to be closed.
export type NetworkService = {
    --- Register the game's default starting area for new games, including --skip-menu.
    SetStartingCell: (self: NetworkService, cell: string) -> (),
    --- Load a new private world. Wait for WorldPrepared before playing an intro or calling EnterWorld.
    PrepareNewGame: (self: NetworkService, name: string) -> (),
    --- Open a world locally with no listener. Resuming uses the saved position. Extra cells are optional preloads.
    StartSinglePlayer: (self: NetworkService, cell: string | {string}, worldId: string?, name: string?) -> (),
    --- Locally created private worlds for the active GameId, most recently saved first.
    GetSinglePlayerWorlds: (self: NetworkService) -> {string},
    --- Start a local server with the game's ordered content and connect this client to it.
    --- Pass a cell name, Esm3ExteriorCell:x:y, or an ordered list of cells. The first cell is the spawn. Extra cells are optional preloads.
    --- Omit worldId to create a new world. Pass a saved UUID to resume it with matching content and cell.
    --- Pass true for chooseCharacter to wait for CharactersReady instead of resuming the default or creating Player.
    --- Defaults to localhost. Supply a LAN IP or 0.0.0.0 to accept players with an invite.
    --- Private worlds require copyPrivate and a new name. The hosted copy has its own character roster.
    Host: (self: NetworkService, port: number, cell: string | {string}, worldId: string?, chooseCharacter: boolean?, bindAddress: string?, name: string?, copyPrivate: boolean?) -> (),
    --- Local private and hosted worlds for the active GameId. LastPlayed is a Unix timestamp. An empty Status means available.
    GetWorlds: (self: NetworkService) -> {NetworkWorld},
    GetListenAddresses: (self: NetworkService) -> {string},
    --- Accept numeric addresses or localhost without a port. Wildcards are only allowed for listeners.
    IsValidAddress: (self: NetworkService, address: string, listen: boolean?) -> boolean,
    GetWorldName: (self: NetworkService) -> string,
    GetSessionInfo: (self: NetworkService) -> NetworkSession?,
    GetFailureCode: (self: NetworkService) -> string,
    --- Saves characters before shutdown. Games can request a final world checkpoint in addition to periodic saves.
    --- A save error leaves the host active.
    SaveAndEnd: (self: NetworkService) -> (),
    CopyInviteCode: (self: NetworkService) -> boolean,
    --- The private invite for this hosting session. Nil for local games and guests. Never log this value.
    GetInviteCode: (self: NetworkService) -> string?,
    --- Return the current world's UUID after admission, or nil while disconnected or connecting.
    GetWorldId: (self: NetworkService) -> string?,
    --- Connect by IPv4 or IPv6 address. An invite is required for remote hosts, even from the same machine.
    --- Pass true for chooseCharacter to choose or create a character before admission.
    Join: (self: NetworkService, address: string, port: number, chooseCharacter: boolean?, inviteCode: string?) -> (),
    --- Read-only list for this account and world during selection. The last played character comes first.
    GetCharacters: (self: NetworkService) -> ({ NetworkCharacter }, boolean),
    --- Request admission with a character from the list.
    SelectCharacter: (self: NetworkService, id: string) -> (),
    --- Request a new character and play it. Names are unique per account in this world, up to 64 UTF-8 bytes.
    CreateCharacter: (self: NetworkService, name: string) -> (),
    --- Return the current character's UUID after admission, or nil.
    GetCharacterId: (self: NetworkService) -> string?,
    --- Start gameplay after WorldPrepared for a new private world, or Connected for multiplayer.
    EnterWorld: (self: NetworkService) -> (),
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
    --- The private starting scene is loaded. Simulation stays paused until EnterWorld.
    WorldPrepared: Signal<>,
    --- Fired when preparation or admission fails.
    ConnectionFailed: Signal<string>,
    --- Fired after a requested disconnect, cancellation, or loss of the connection.
    Disconnected: Signal<string>,
}
