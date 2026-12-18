declare extern type ContainerRecord extends WorldObjectRecord with
    read Capacity: number
    read Flags: number
    read Contents: {RecordInventoryEntry}
end
