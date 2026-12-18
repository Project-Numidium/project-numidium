export type EnchantmentDraft = {
    Source: EnchantmentRecord?,
    RecordId: string?,
    Type: EnchantmentType?,
    Cost: number?,
    Charge: number?,
    Flags: number?,
    Effects: DraftEffects,
}
