declare extern type ArmorRecord extends ItemRecord with
    read Type: ArmorType
    read Health: number
    read Armor: number
    read EnchantmentId: string
    read Enchantment: EnchantmentRecord?
    read EnchantCapacity: number
    read Parts: {RecordPart}
end
