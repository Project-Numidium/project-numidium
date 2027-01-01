declare extern type TES4ScriptRecord extends Record with
    --- Compiled blocks. Filter is a one-based operand index for reference events or a MenuMode ID.
    read Events: {{Name: string, Filter: number?}}?
    read Programs: {{Bytecode: string, Stage: number, Entry: number, Offset: number, Count: number?}}?
    read Operands: {{Id: string?, Form: number?, Variable: number?}}?
    read Variables: {{Index: number, Name: string}}?
end
