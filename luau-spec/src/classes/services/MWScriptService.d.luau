--- SERVER only. Handlers run synchronously inside the original script.
export type MWScriptService = {
    RegisterCommand: (self: MWScriptService, name: string, handler: (MWScriptContext, ...any) -> ()) -> (),
    RegisterFunction: (self: MWScriptService, name: string, handler: (MWScriptContext, ...any) -> (number | boolean)) -> (),
    --- Read a declared local on the attached script in the player's scope. Missing locals or non-player actors return nil.
    GetObjectLocal: (self: MWScriptService, actor: Actor, object: WorldObject, name: string) -> number?,
    --- Write a declared local using its original numeric type. Returns false for missing locals or non-player actors.
    SetObjectLocal: (self: MWScriptService, actor: Actor, object: WorldObject, name: string, value: number) -> boolean,
    --- Update a character-scoped global if it exists in the loaded content.
    SetCharacterGlobal: (self: MWScriptService, actor: Actor, name: string, value: number) -> (),
    SetGlobalScope: (self: MWScriptService, name: string, scope: "World" | "Session" | "Character") -> (),
    SetScriptScope: (self: MWScriptService, name: string, scope: "World" | "Session" | "Character" | "Object" | "CharacterObject") -> (),
}
