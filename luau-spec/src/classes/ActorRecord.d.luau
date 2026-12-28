declare extern type ActorRecord extends WorldObjectRecord with
    read Level: number
    read Flags: number
    --- Optional FaceGen geometry weights from the actor's content record.
    read SymmetricShapeWeights: {number}?
    read AsymmetricShapeWeights: {number}?
    read Spells: {string}
    read Contents: {RecordInventoryEntry}
end
