export type OBScriptReference = {Id: string, Form: number?}
export type OBScriptOperand = OBScriptReference | number

--- Server only. Register a unique command by its full 16-bit opcode.
--- Return a number for functions, or nil for commands without a result.
export type OBScriptService = {
    RegisterCommand: (self: OBScriptService, opcode: number,
        handler: (OBScriptReference, {OBScriptOperand}) -> number?) -> (),
}
