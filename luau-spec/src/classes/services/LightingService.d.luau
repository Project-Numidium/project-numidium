--- World-space capsule of illuminated fog. Equal endpoints create a sphere.
export type LightVolume = {
    Start: Vector3,
    Finish: Vector3,
    --- Radius in world units, 1 to 65536.
    Radius: number,
    --- Linear RGB components in [0, 1].
    Color: Vector3,
    --- Local extinction and in-scattering weight in [0, 1].
    Density: number,
}

--- Match exactly one case-insensitive model path (optional meshes/ prefix) or record ID.
--- Record rules take priority. Point restores the authored light for a matching exception.
export type LightOverride = {
    Model: string?,
    RecordId: string?,
    Type: "Spot" | "Point",
    --- Required nonzero local axis for Spot. Rotates with the fixture.
    Direction: Vector3?,
    --- Local displacement from the reference origin, scaled and rotated with the fixture.
    Offset: Vector3?,
    --- Half-angles in degrees, 0 <= inner < outer <= 89. Defaults to 30 and 60.
    InnerAngle: number?,
    --- Minimum outer half-angle is 1 degree.
    OuterAngle: number?,
    --- Linear multiplier from 0 to 8. Defaults to 1.
    Intensity: number?,
    --- Fraction of intensity outside the cone. Defaults to 0.
    AmbientSpill: number?,
    --- Request a local shadow map if the profile and shadow settings allow it.
    CastShadows: boolean?,
}

export type LightingProfile = {
    --- Strength of the environment’s low sun colors.
    Twilight: number?,
    --- Balance between rose and amber in low sunlight.
    TwilightWarmth: number?,
    --- Suppress outdoor ambient fill at night.
    NightDarkness: number?,
    --- Diffuse fill from visible moons.
    Moonlight: number?,
    --- Concentrate the light from nearby lamps.
    LocalLightBoost: number?,
    --- Separation between sunlit and shadowed air.
    ShaftContrast: number?,
    --- Illumination of thin cloud edges.
    CloudRim: number?,
    --- Separate cool shadows from warm highlights outdoors.
    SplitTone: number?,
    --- Upper exposure multiplier for eye adaptation, 1–1.9. Default 1.9.
    AdaptationLimit: number?,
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
    --- Radius in world units. Zero uses the original kernel. Range 0 to 64, default 0.
    OcclusionRadius: number?,
    --- Number of horizon slices (integer). Range 2 to 6, default 3.
    OcclusionSlices: number?,
    --- Screen-space ray length in world units. Zero uses the original five steps. Range 0 to 48, default 0.
    ContactLength: number?,
    --- Integer level. -1 follows settings, 0 sky, 1 terrain, 2 objects, 3 effects, 4 actors. Range -1 to 4, default -1.
    ReflectionDetail: number?,
    --- Depth-dependent light absorption. Range 0 to 1, default 0.
    WaterAbsorption: number?,
    --- Water surface slope multiplier. Range 0 to 2, default 1.
    WaveStrength: number?,
    --- Reflection roughness and horizon filtering. Range 0 to 1, default 0.
    ReflectionBlur: number?,
    --- Directional spatial anti-aliasing. Range 0 to 1, default 0.
    EdgeSmoothing: number?,
    --- Contrast-adaptive sharpening. Range 0 to 1, default 0.
    Sharpness: number?,
    --- Underwater extinction and scattering, 0 to 1.
    Underwater: number?,
    --- Blocker-dependent shadow filtering, 0 to 1.
    Penumbra: number?,
    --- Accumulated temporal AA, 0 to 1. Zero follows video settings.
    TemporalAA: number?,
    --- Sun glare, 0 to 1. Defaults to 0.
    SunGlare: number?,
    --- Lens flare, 0 to 1. Defaults to 0.
    LensFlare: number?,
    --- Eye adaptation, 0 to 1. Defaults to 0.
    EyeAdaptation: number?,
    --- Air scattering, 0 to 1. Defaults to 0.
    AirScattering: number?,
    --- Volumetric fog, 0 to 1. Defaults to 0.
    VolumetricFog: number?,
    --- Sun shafts, 0 to 1. Defaults to 0.
    SunShafts: number?,
    --- Cloud shadows, 0 to 1. Defaults to 0.
    CloudShadows: number?,
    --- Cloud lighting, 0 to 1. Defaults to 0.
    CloudLighting: number?,
    --- Cloud coverage, 0 to 1. Defaults to 0.
    CloudCoverage: number?,
    --- Cloud density, 0 to 1. Defaults to 0.
    CloudDensity: number?,
    --- Base height in world units, 2000 to 64000. Defaults to 12000.
    CloudAltitude: number?,
    --- Radius multiplier for placed interior lights only, 0.25 to 3. Defaults to 1.
    InteriorReach: number?,
    --- Multiplier for ambient and directional light in interiors, 0 to 3. Defaults to 1.
    InteriorFill: number?,
    --- Minimum interior ambient channel before the fill multiplier, 0 to 1.
    InteriorFloor: number?,
    --- World-space indirect diffuse strength for interiors and exteriors, 0 to 3. Requires BounceQuality.
    WorldBounce: number?,
    --- Amount of world-space bounce reaching volumetric media, 0 to 1.
    BounceScattering: number?,
    --- Directional irradiance grid quality, integer 0 (off) to 3 (fine).
    BounceQuality: number?,
    --- Override the point light radius multiplier (1 to 100). Zero uses the graphics setting.
    LightRadiusScale: number?,
    --- Radius-normalized quadratic coefficient (0 to 256). Zero keeps inverse-distance lighting.
    QuadraticAttenuation: number?,
    --- Maximum displacement of flickering lights in world units (0 to 1024).
    FlickerMovement: number?,
    --- Blend placed lights toward authored or overridden cones. Zero treats all lights as points.
    Spotlights: number?,
    --- Maximum concurrent spotlight shadow maps, integer 0 to 2. Defaults to 0.
    SpotShadowCount: number?,
    --- Local light scattering, 0 to 1. Defaults to 0.
    LocalScattering: number?,
    --- Depth-based occlusion of local light and moon shafts, 0 to 1. Defaults to 0.
    VolumeShadows: number?,
    --- Forward scattering bias, 0 to 1. Defaults to 0.
    Anisotropy: number?,
    --- Interior dust density, 0 to 1. Defaults to 0.
    InteriorScattering: number?,
    --- Low lying mist near visible surfaces, 0 to 1. Defaults to 0.
    GroundMist: number?,
    --- Mist above the water plane, 0 to 1. Defaults to 0.
    RiverMist: number?,
    --- Height of rising water mist, 0 to 1. Zero retains only the low layer and is the default.
    MistHeight: number?,
    --- Curl and distortion of rising water mist, 0 to 1. Defaults to 0.5.
    MistTurbulence: number?,
    --- Spreading and thinning with height, 0 to 1. Defaults to 0.5.
    MistDispersion: number?,
    --- Rise and wind speed of water mist, 0 to 1. Zero freezes motion. Defaults to 0.5.
    MistSpeed: number?,
    --- Fractional coverage control for rising water mist, 0 to 1. Defaults to 0.5.
    MistCoverage: number?,
    --- Scattering from visible moons, 0 to 1. Defaults to 0.
    MoonShafts: number?,
    --- Sun shafts below the water surface, 0 to 1. Defaults to 0.
    UnderwaterShafts: number?,
    --- Intensity of mod-supplied light volumes, 0 to 1. Defaults to 0.
    LightVolumes: number?,
    --- Shared volume tier from 0 (off) to 4 (Ultra).
    VolumeQuality: number?,
    --- Integer resolution and sampling tier, 0 (off) to 3.
    CloudQuality: number?,
    --- Rain response multiplied by SurfaceMoisture independently of EnvironmentBlend, 0 to 1. Defaults to 0.
    Wetness: number?,
    --- Puddles, 0 to 1. Defaults to 0.
    Puddles: number?,
    --- Physical lighting, 0 to 1. Defaults to 0.
    MaterialResponse: number?,
    --- Parallax, 0 to 1. Defaults to 0.
    Parallax: number?,
    --- Leaf transmission, 0 to 1. Defaults to 0.
    LeafTransmission: number?,
    --- Wind movement, 0 to 1. Defaults to 0.
    WindResponse: number?,
    --- Foliage lighting, 0 to 1. Defaults to 0.
    FoliageLight: number?,
    --- Screen reflections, 0 to 1. Defaults to 0.
    Reflections: number?,
    --- Reflection probe, 0 to 1. Defaults to 0.
    ReflectionProbe: number?,
    --- Screen bounce, 0 to 1. Defaults to 0.
    IndirectLight: number?,
    --- Diffuse probe, 0 to 1. Defaults to 0.
    Irradiance: number?,
    --- Sampling tier from 0 (disables screen traces and both probe contributions) to 3.
    TraceQuality: number?,
    --- Influence of the local environment, 0 to 1. Zero retains the base profile.
    EnvironmentBlend: number?,
}

--- Optional multipliers from 0.25 to 4, except Temperature (offset), moisture and the weights below.
export type LightingEnvironment = {
    LocalScattering: number?,
    GroundMist: number?,
    RiverMist: number?,
    MistHeight: number?,
    MistTurbulence: number?,
    MistDispersion: number?,
    MistSpeed: number?,
    MistCoverage: number?,
    UnderwaterShafts: number?,
    --- Outdoor weights from 0 to 1. Omitted weights are zero. Applied through EnvironmentBlend.
    Twilight: number?,
    TwilightWarmth: number?,
    NightDarkness: number?,
    Moonlight: number?,
    LocalLightBoost: number?,
    EmissiveBoost: number?,
    BloomThreshold: number?,
    Exposure: number?,
    Saturation: number?,
    Temperature: number?,
    SkyLight: number?,
    SunScattering: number?,
    HeightFog: number?,
    AerialPerspective: number?,
    Bloom: number?,
    WaveStrength: number?,
    SunGlare: number?,
    VolumetricFog: number?,
    SunShafts: number?,
    CloudCoverage: number?,
    CloudDensity: number?,
    CloudShadows: number?,
    --- Current moisture from 0 (dry) to 1 (saturated). Defaults to 0.
    SurfaceMoisture: number?,
    BounceLight: number?,
}

export type LightingService = {
    --- CLIENT. Tint world luminance before UI composition. Display RGB multipliers are 0 to 4.
    --- Independent of profile changes. Pass nil to restore full color.
    SetMonochromeTint: (self: LightingService, tint: Vector3?) -> (),
    --- CLIENT. Atomically replace up to 256 placed light rules. Rules persist across profile changes and world reloads until replaced or cleared with nil.
    SetLightOverrides: (self: LightingService, rules: {LightOverride}?) -> (),
    --- CLIENT. Replace up to eight local volumes, or clear with nil. Independent of profile edits.
    SetLightVolumes: (self: LightingService, volumes: {LightVolume}?) -> (),
    --- CLIENT. Set lowercase literal substrings of normalized foliage texture paths before loading a world.
    SetFoliagePatterns: (self: LightingService, patterns: {string}) -> (),
    --- CLIENT. Replace local environmental modifiers. Pass nil to clear them.
    SetEnvironment: (self: LightingService, environment: LightingEnvironment?) -> (),
    --- Detached profile after environment blending, or nil in classic mode.
    GetResolvedProfile: (self: LightingService) -> LightingProfile?,
    --- Current world lighting, or nil in classic mode. Returns a detached copy.
    GetProfile: (self: LightingService) -> LightingProfile?,
    --- CLIENT. Configure world lighting. Pass nil for classic rendering. UI and previews are unaffected.
    SetProfile: (self: LightingService, profile: LightingProfile?) -> (),
}
