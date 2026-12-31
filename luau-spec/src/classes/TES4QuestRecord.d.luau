declare extern type TES4QuestRecord extends Record with
    read StageEntries: {{Stage: number, Entry: number}}?
    read Targets: {{Id: string, Form: number, Flags: number}}?
    read QuestFlags: number?
    read Priority: number?
    read ScriptId: string?
    read Programs: {{Bytecode: string, Stage: number, Entry: number, Offset: number, Count: number?}}?
    read Operands: {{Id: string?, Form: number?, Variable: number?}}?
    read TES4Conditions: {TES4Condition}?
end
