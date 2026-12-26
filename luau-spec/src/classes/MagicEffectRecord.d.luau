declare extern type MagicEffectRecord extends Record with
    read Description: string
    read Icon: string
    read MagnitudeUnit: "None" | "Feet" | "Level" | "Percentage" | "Points" | "TimesInt"
    read NameSetting: string
    read CastingId: string
    read BoltId: string
    read BoltSoundId: string
    read AreaId: string
    read AreaSoundId: string
    read Red: number
    read Green: number
    read Blue: number
    read ParticleTexture: string
    read CastSoundId: string
    read HitId: string
    read HitSoundId: string
    read SchoolId: string
    read BaseCost: number
    read Speed: number
    read Flags: number
end
