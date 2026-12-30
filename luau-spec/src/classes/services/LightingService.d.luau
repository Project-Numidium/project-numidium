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
    --- Filmic curve, 0 to 1. Defaults to 0.
    Filmic: number?,
    --- Contrast, 0.5 to 1.5. Defaults to 1.
    Contrast: number?,
    --- Saturation, 0 to 2. Defaults to 1.
    Saturation: number?,
    --- Warmth, -1 to 1. Defaults to 0.
    Temperature: number?,
    --- Shadow detail, 0 to 1. Defaults to 0.
    ShadowLift: number?,
    --- Indirect light, 0 to 1. Defaults to 0.
    BounceLight: number?,
    --- Specular response, 0 to 1. Defaults to 0.
    SpecularResponse: number?,
    --- Aerial perspective, 0 to 1. Defaults to 0.
    AerialPerspective: number?,
    --- Low mist, 0 to 1. Defaults to 0.
    HeightFog: number?,
    --- Emission boost, 0 to 4. Defaults to 0.
    EmissiveBoost: number?,
    --- Bloom intensity, 0 to 1. Defaults to 0.
    Bloom: number?,
    --- Threshold, 0 to 4. Defaults to 1.
    BloomThreshold: number?,
    --- Radius, 0 to 1. Defaults to 0.5.
    BloomRadius: number?,
}

export type LightingService = {
    --- Current world lighting, or nil in classic mode. Returns a detached copy.
    GetProfile: (self: LightingService) -> LightingProfile?,
    --- CLIENT. Configure world lighting. Pass nil for classic rendering. UI and previews are unaffected.
    SetProfile: (self: LightingService, profile: LightingProfile?) -> (),
}
