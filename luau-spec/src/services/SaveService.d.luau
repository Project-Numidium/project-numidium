type PlayerDetails = { PlayerName: string, Level: number, ClassName: string? }

export type Character = PlayerDetails & { Handle: SaveCharacter }

export type SaveMetadata = PlayerDetails & {
    CellName: string?, CurrentDay: number?, InGameDate: string?, TimePlayed: number?, Health: number?, MaximumHealth: number?,
}

export type SaveEntry = {
    Handle: SaveSlot, Description: string, HasScreenshot: boolean, Timestamp: number, TimestampText: string?,
    Metadata: SaveMetadata,
}

export type SaveRequest = { Completed: Signal<string> }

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
