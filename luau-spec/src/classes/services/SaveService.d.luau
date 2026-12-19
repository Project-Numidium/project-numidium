export type SaveService = {
    GetWorlds: (self: SaveService) -> { SavedWorld },
    GetWorldCharacters: (self: SaveService, world: string) -> ({ WorldCharacter }, boolean),
    GetSnapshots: (self: SaveService, world: string, character: string) -> { WorldSnapshot },
    GetWorldScreenshot: (self: SaveService, world: string, character: string, snapshot: string?) -> ImageResource?,
    --- A snapshot restores world state and the character's location. By default the latest character save is used.
    --- @param restoreCharacter Set true only to replace the selected character's progress with the snapshot version.
    PlayWorld: (self: SaveService, world: string, character: string?, snapshot: string?, newName: string?,
        restoreCharacter: boolean?) -> (boolean, string?),
    CanSnapshot: (self: SaveService) -> boolean,
    SaveSnapshot: (self: SaveService, name: string, kind: "Manual" | "Quick" | "Auto", overwrite: string?) -> (SaveRequest | false, string?),
    DeleteSnapshot: (self: SaveService, world: string, character: string, snapshot: string) -> (boolean, string?),
    GetSuggestedName: (self: SaveService) -> string?,
}
