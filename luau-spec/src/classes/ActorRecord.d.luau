declare extern type ActorRecord extends WorldObjectRecord with
    read Level: number
    read Flags: number
    read Spells: {string}
    read Contents: {RecordInventoryEntry}
end
