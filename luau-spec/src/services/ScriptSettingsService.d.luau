export type ScriptSettingsPageInfo = { Id: number, Name: string, SearchHints: string }

export type ScriptSettingsService = {
    GetPages: (self: ScriptSettingsService) -> { ScriptSettingsPageInfo },
    GetRevision: (self: ScriptSettingsService) -> number,
    Save: (self: ScriptSettingsService) -> (),
}
