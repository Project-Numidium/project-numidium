export type DialogueCondition = {
    Function: string,
    Variable: string,
    -- 0 through 5 correspond to ==, ~=, >, >=, < and <=.
    Comparison: number,
    Value: number,
}
