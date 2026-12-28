export type SavedWorld = {
    GameId: string,
    --- Empty for a matching file list. PlayWorld also validates the saved fingerprint during preparation.
    Status: string,
    Files: { string },
    Id: string, Name: string, LastPlayed: number, LastPlayedText: string?, Created: number?,
}
