export type EnchantableDraft<T> = ItemDraft<T> & {
    EnchantCapacity: number?,
    Enchantment: EnchantmentRecord?,
}
