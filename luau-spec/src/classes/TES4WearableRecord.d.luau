declare extern type TES4WearableRecord extends ItemRecord with
    read HeavyArmor: boolean?
    read MaleModel: string
    read FemaleModel: string
    read MaleWorldModel: string
    read FemaleWorldModel: string
    read Armor: boolean
    read Slots: number
end
