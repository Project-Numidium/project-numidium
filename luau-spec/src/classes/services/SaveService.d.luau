--- Available to application scripts after EngineReady, including replica scenes.
--- Private snapshots can omit the native renderer's thumbnail and calendar suggestion.
export type SaveService = {
    --- Private saves for the active GameId only, including same-game content mismatches.
    GetWorlds: (self: SaveService) -> { SavedWorld },
    GetWorldCharacters: (self: SaveService, world: string) -> { WorldCharacter },
    GetSnapshots: (self: SaveService, world: string, character: string) -> { WorldSnapshot },
    GetWorldScreenshot: (self: SaveService, world: string, character: string, snapshot: string?) -> ImageResource?,
    --- Restore the world and its only character together. Omit snapshot to resume the latest save.
    PlayWorld: (self: SaveService, world: string, character: string, snapshot: string?) -> (boolean, string?),
    CanSnapshot: (self: SaveService) -> boolean,
    --- True while an accepted automatic snapshot is pending, including the frame before the write.
    IsAutosaving: (self: SaveService) -> boolean,
    SaveSnapshot: (self: SaveService, name: string, kind: "Manual" | "Quick" | "Auto", overwrite: string?) -> (SaveRequest | false, string?),
    DeleteSnapshot: (self: SaveService, world: string, character: string, snapshot: string) -> (boolean, string?),
    GetSuggestedName: (self: SaveService) -> string?,
}
