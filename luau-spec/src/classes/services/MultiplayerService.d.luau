--- Read-only session information for an admitted client or an authoritative server.
export type MultiplayerService = {
    --- The execution role. An embedded host runs one VM for each role.
    Role: "Server" | "Client",
    WorldId: string,
    --- The local character UUID on the client. Absent on the server.
    CharacterId: string?,
    --- Server only. Receives the character UUID after admission.
    PlayerJoined: Signal<string>?,
    --- Server only. Receives the character UUID when a player disconnects.
    PlayerLeft: Signal<string>?,
    --- Fired before this VM closes on normal shutdown or disconnect.
    Stopping: Signal<>,
}
