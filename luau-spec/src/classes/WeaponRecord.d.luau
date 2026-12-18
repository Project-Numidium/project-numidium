declare extern type WeaponRecord extends ItemRecord with
    read Type: WeaponType
    read Health: number
    read Speed: number
    read Reach: number
    read EnchantmentId: string
    read Enchantment: EnchantmentRecord?
    read EnchantCapacity: number
    read Flags: number
    read Chop: {number}
    read Slash: {number}
    read Thrust: {number}
end
