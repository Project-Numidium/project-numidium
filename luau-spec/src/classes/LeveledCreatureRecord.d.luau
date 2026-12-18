declare extern type LeveledCreatureRecord extends Record with
    read Entries: {RecordLevelEntry}
    read ChanceNone: number
    read Flags: number
end
