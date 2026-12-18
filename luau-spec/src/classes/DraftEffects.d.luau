export type DraftEffects = {
    [number]: RecordEffect,
    Add: (self: DraftEffects, effect: MagicEffectRecord, parameters: EffectParameters?) -> (),
}
