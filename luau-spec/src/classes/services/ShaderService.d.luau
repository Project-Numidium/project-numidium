export type ShaderParameter = {
    Id: string,
    Label: string,
    Minimum: number,
    Maximum: number,
    Default: number,
    Step: number,
}

export type ShaderEffect = {
    Id: string,
    Name: string,
    Revision: number,
    Stage: ("hdr" | "display")?,
    Divisor: number?,
    Author: string?,
    Description: string?,
    Error: string?,
    Parameters: {ShaderParameter},
}

export type ShaderPass = {
    Id: string,
    Values: {[string]: number}?,
}

--- Application CLIENT only, available at EngineReady. Local graphics preferences never enter a save or server.
export type ShaderService = {
    --- Refresh VFS effects and compile changed sources. A failed edit keeps the last working program.
    --- Pass false to skip files with unchanged timestamps when polling.
    GetEffects: (self: ShaderService, force: boolean?) -> {ShaderEffect},
    --- Replace the ordered chain atomically. Up to eight distinct passes, HDR before display.
    SetChain: (self: ShaderService, passes: {ShaderPass}) -> (),
    --- Enable GPU timestamps independently from F3/F4. Disable when the panel is closed.
    SetProfiling: (self: ShaderService, enabled: boolean) -> (),
    --- Completed GPU frame and ordered pass times in ms. Unavailable samples are omitted.
    GetTimings: (self: ShaderService) -> (number?, {number}),
    --- The active game's local preset data. Missing until the first save.
    GetPreferences: (self: ShaderService) -> string?,
    --- Store up to 64 KiB for the active game.
    SavePreferences: (self: ShaderService, data: string) -> boolean,
}
