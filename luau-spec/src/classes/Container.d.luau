declare extern type Container extends WorldObject with
    read Morrowind: MorrowindReference?
    read Owner: string
    read Faction: string
    read Locked: boolean
    read LockLevel: number
    read Trapped: boolean
    read Record: ContainerRecord?
    read Inventory: Inventory?
end
