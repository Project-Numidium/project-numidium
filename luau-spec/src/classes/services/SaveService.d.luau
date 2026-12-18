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
    --- Last saved or loaded slot for the current character, if available.
    GetLastSave: (self: SaveService) -> SaveEntry?,
    GetCurrentCharacter: (self: SaveService) -> SaveCharacter?,
    GetSuggestedName: (self: SaveService) -> string?,
    CanSave: (self: SaveService) -> boolean,
    GetCharacters: (self: SaveService) -> ({ SaveCharacterEntry }, SaveCharacter?),
    GetSaves: (self: SaveService, character: SaveCharacter) -> { SaveEntry },
    GetScreenshot: (self: SaveService, slot: SaveSlot) -> ImageResource?,
    CreateSave: (self: SaveService, description: string) -> (SaveRequest | false, string?),
    OverwriteSave: (self: SaveService, slot: SaveSlot, description: string) -> (SaveRequest | false, string?),
    Load: (self: SaveService, slot: SaveSlot) -> (boolean, string?),
    Delete: (self: SaveService, slot: SaveSlot) -> (boolean, string?),
}
