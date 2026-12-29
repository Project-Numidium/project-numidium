export type LightingProfile = {
    --- Linear multiplier before highlight compression, from 0.01 to 16.
    Exposure: number,
    --- The following strengths range from 0 (off) to 1.
    AmbientOcclusion: number,
    ContactShadows: number,
    ShadowSoftness: number,
}

export type LightingService = {
    --- CLIENT. Configure world lighting. Pass nil for classic rendering. UI and previews are unaffected.
    SetProfile: (self: LightingService, profile: LightingProfile?) -> (),
}
