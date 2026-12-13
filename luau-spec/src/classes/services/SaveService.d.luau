export type SaveService = {
    GetCurrentCharacter: (self: SaveService) -> SaveCharacter?,
    GetSuggestedName: (self: SaveService) -> string?,
    CanSave: (self: SaveService) -> boolean,
    GetCharacters: (self: SaveService) -> ({ Character }, SaveCharacter?),
    GetSaves: (self: SaveService, character: SaveCharacter) -> { SaveEntry },
    GetScreenshot: (self: SaveService, slot: SaveSlot) -> ImageResource?,
    CreateSave: (self: SaveService, description: string) -> (SaveRequest | false, string?),
    OverwriteSave: (self: SaveService, slot: SaveSlot, description: string) -> (SaveRequest | false, string?),
    Load: (self: SaveService, slot: SaveSlot) -> (boolean, string?),
    Delete: (self: SaveService, slot: SaveSlot) -> (boolean, string?),
}
