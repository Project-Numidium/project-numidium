declare extern type LeveledItemRecord extends Record with
    read Entries: {RecordLevelEntry}
    read ChanceNone: number
    read Flags: number
end
