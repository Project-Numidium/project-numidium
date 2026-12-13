export type ScriptSettingsService = {
    GetPages: (self: ScriptSettingsService) -> { ScriptSettingsPageInfo },
    GetRevision: (self: ScriptSettingsService) -> number,
    Save: (self: ScriptSettingsService) -> (),
}
