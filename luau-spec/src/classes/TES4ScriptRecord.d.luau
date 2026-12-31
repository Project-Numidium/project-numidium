declare extern type TES4ScriptRecord extends Record with
    read Programs: {{Bytecode: string, Stage: number, Entry: number, Offset: number, Count: number?}}?
    read Operands: {{Id: string?, Form: number?, Variable: number?}}?
    read Variables: {{Index: number, Name: string}}?
end
