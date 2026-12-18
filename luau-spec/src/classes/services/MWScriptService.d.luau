--- SERVER only. Handlers run synchronously inside the original script.
export type MWScriptService = {
    RegisterCommand: (self: MWScriptService, name: string, handler: (MWScriptContext, ...any) -> ()) -> (),
    RegisterFunction: (self: MWScriptService, name: string, handler: (MWScriptContext, ...any) -> (number | boolean)) -> (),
    --- Update a character-scoped global if it exists in the loaded content.
    SetCharacterGlobal: (self: MWScriptService, actor: Actor, name: string, value: number) -> (),
    SetGlobalScope: (self: MWScriptService, name: string, scope: "World" | "Session" | "Character") -> (),
    SetScriptScope: (self: MWScriptService, name: string, scope: "World" | "Session" | "Character" | "Object" | "CharacterObject") -> (),
}
