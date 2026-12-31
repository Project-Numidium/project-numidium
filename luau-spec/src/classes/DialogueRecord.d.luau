declare extern type DialogueRecord extends Record with
    read Type: number
    --- TES4 child INFO record IDs after plugin overrides. Conditions determine selection.
    read InfoIds: {string}?
    read QuestIds: {string}?
    read TES4Conditions: {{Entry: number, Flags: number, FunctionId: number, Comparison: number, Parameter1: number, Parameter2: number, FormId: string?}}?
end
