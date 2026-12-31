declare extern type TES4IdleRecord extends Record with
    read Motion: string?
    read Group: number?
    read ParentId: string?
    read PreviousId: string?
    read TES4Conditions: {TES4Condition}?
end
