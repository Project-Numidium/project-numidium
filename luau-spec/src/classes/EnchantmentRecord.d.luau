declare extern type EnchantmentRecord extends Record with
    read Type: EnchantmentType
    read Cost: number
    read Charge: number
    read Flags: number
    read Effects: {RecordEffect}
end
