export type LightingProfile = {
    --- Linear multiplier before highlight compression, from 0.01 to 16.
    Exposure: number,
    --- The following strengths range from 0 (off) to 1.
    AmbientOcclusion: number,
    ContactShadows: number,
    ShadowSoftness: number,
    --- Directional haze and cloud illumination around the visible sun. Defaults to 0.
    SunScattering: number?,
    --- Ambient light from the sky hemisphere. Defaults to 0.
    SkyLight: number?,
}

export type LightingService = {
    --- Current world lighting, or nil in classic mode. Returns a detached copy.
    GetProfile: (self: LightingService) -> LightingProfile?,
    --- CLIENT. Configure world lighting. Pass nil for classic rendering. UI and previews are unaffected.
    SetProfile: (self: LightingService, profile: LightingProfile?) -> (),
}
