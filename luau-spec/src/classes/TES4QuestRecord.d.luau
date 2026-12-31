declare extern type TES4QuestRecord extends Record with
    read QuestFlags: number?
    read Priority: number?
    read ScriptId: string?
    read Programs: {{Bytecode: string, Stage: number, Entry: number, Offset: number, Count: number?}}?
    read Operands: {{Id: string?, Form: number?, Variable: number?}}?
    read TES4Conditions: {{Entry: number, Flags: number, FunctionId: number, Comparison: number, Parameter1: number, Parameter2: number, FormId: string?}}?
end
