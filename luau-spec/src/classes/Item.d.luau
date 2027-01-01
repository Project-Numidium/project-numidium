declare extern type Item extends WorldObject with
    read Morrowind: MorrowindReference?
    read Record: ItemRecord?
    read Count: number
    read Weight: number
    read Condition: number
    read Charge: number
    read Soul: string
    read Owner: string
    read Faction: string
    read Script: string
    read EquippedSlot: string?
end
