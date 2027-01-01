export type PersistenceScope = "Character" | "CharacterWorld" | "World"
export type PersistentValue = boolean | number | string | {PersistentValue} | {[string]: PersistentValue}

export type PersistenceService = {
    Encode: (self: PersistenceService, value: PersistentValue) -> string,
    Decode: (self: PersistenceService, bytes: string) -> PersistentValue,
    -- SERVER only. Pass nil for the actor in World scope. Setting nil deletes the page.
    Get: (self: PersistenceService, scope: PersistenceScope, actor: Actor?, namespace: string, key: string) -> PersistentValue?,
    Set: (self: PersistenceService, scope: PersistenceScope, actor: Actor?, namespace: string, key: string, value: PersistentValue?) -> (),
    --- SERVER only.
    --- Request an autosave according to the current server's save policy.
    RequestAutosave: ((self: PersistenceService) -> ())?,
}
