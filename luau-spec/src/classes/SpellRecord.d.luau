declare extern type SpellRecord extends Record with
    read Type: SpellType
    read Cost: number
    read Flags: number
    read Effects: {RecordEffect}
end
