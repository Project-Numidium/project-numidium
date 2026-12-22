declare extern type MagicEffectRecord extends Record with
    read Description: string
    read Icon: string
    read MagnitudeUnit: "None" | "Feet" | "Level" | "Percentage" | "Points" | "TimesInt"
    read NameSetting: string
    read CastingId: string
    read ParticleTexture: string
    read CastSoundId: string
    read HitId: string
    read HitSoundId: string
    read SchoolId: string
    read BaseCost: number
    read Speed: number
    read Flags: number
end
