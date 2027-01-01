export type OBScriptReference = {Id: string, Form: number?}
export type OBScriptOperand = OBScriptReference | number

export type OBScriptFunction = {
    FunctionId: number, Opcode: number, Name: string, Alias: string,
    --- Comma-separated parameter types. A trailing ? denotes an optional parameter.
    Parameters: string,
    ResultType: "Reference" | "Number" | "Unspecified",
    IsReference: boolean, IsCondition: boolean,
}

--- Server only. Register by name, alias or full 16-bit opcode.
--- Return a number for functions, or nil for commands without a result.
export type OBScriptService = {
    --- Metadata lookup takes a condition/function ID (without 0x1000), name or alias.
    GetFunction: (self: OBScriptService, idOrName: number | string) -> OBScriptFunction?,
    RegisterCommand: (self: OBScriptService, opcode: number | string,
        handler: (OBScriptReference, {OBScriptOperand}) -> number?) -> (),
}
