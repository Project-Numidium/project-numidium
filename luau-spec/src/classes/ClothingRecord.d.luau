declare extern type ClothingRecord extends ItemRecord with
    read Type: ClothingType
    read EnchantmentId: string
    read Enchantment: EnchantmentRecord?
    read EnchantCapacity: number
    read Parts: {RecordPart}
end
