declare extern type BookRecord extends ItemRecord with
    read Text: string
    read IsScroll: boolean
    read SkillId: string
    read EnchantmentId: string
    read Enchantment: EnchantmentRecord?
    read EnchantCapacity: number
end
