local Services = Numidium.Services
local Lighting = Services.LightingService
local WeatherLighting = {}

-- These are artistic modifiers on top of the region's authored sky, sun
-- and fog colours. The game clock and weather blend are replicated already.
local profiles = {
    Clear = {},
    Cloudy = {SkyLight = 1.06, Temperature = -0.04, SunScattering = 0.84},
    Foggy = {Saturation = 0.84, HeightFog = 1.75, AerialPerspective = 1.25, SunScattering = 0.5},
    Overcast = {Saturation = 0.92, SkyLight = 1.14, SunScattering = 0.65, Temperature = -0.06},
    Rain = {Saturation = 0.9, WaveStrength = 1.16, HeightFog = 1.26, Temperature = -0.09, Bloom = 1.12},
    Thunderstorm = {Exposure = 0.95, WaveStrength = 1.32, SkyLight = 0.8, HeightFog = 1.3, Temperature = -0.12},
    Ashstorm = {Saturation = 0.86, Temperature = 0.16, AerialPerspective = 0.55, HeightFog = 1.4, SkyLight = 0.75},
    Blight = {Saturation = 0.94, Temperature = 0.11, AerialPerspective = 0.45, HeightFog = 1.5, SkyLight = 0.65},
    Snow = {Exposure = 0.94, Temperature = -0.12, AerialPerspective = 1.2, Bloom = 0.77},
    Blizzard = {Exposure = 0.9, Temperature = -0.16, HeightFog = 1.66, WaveStrength = 1.25, Bloom = 0.62},
}
local indoor = {BounceLight = 1.12, Temperature = 0.04, Exposure = 1.05, Bloom = 0.85}
local night = {Exposure = 1.08, Temperature = -0.08, SkyLight = 0.86, Bloom = 1.15}
local keys = {'Exposure', 'Saturation', 'Temperature', 'SkyLight', 'SunScattering', 'AerialPerspective', 'HeightFog', 'WaveStrength', 'Bloom'}

function WeatherLighting.Sample(state, progress, hour, result)
    if not state then
        return indoor
    end

    local current = profiles[state.Current.RecordId] or profiles.Clear
    local target = if state.Next then profiles[state.Next.RecordId] or profiles.Clear else current
    local darkness = math.clamp((math.abs(hour - 12) - 5) / 2.5, 0, 1)
    darkness = darkness * darkness * (3 - 2 * darkness)

    for _, key in keys do
        local neutral = if key == 'Temperature' then 0 else 1
        local a = current[key] or neutral
        local b = target[key] or neutral
        local value = a + (b - a) * progress

        if night[key] then
            local offset = darkness * (night[key] - neutral)
            value = if key == 'Temperature' then value + offset else value * (1 + offset)
        end

        result[key] = value
    end

    return result
end

local modifiers = {}

function WeatherLighting.Apply(state, progress)
    if Lighting then
        local hour = if state then Services.TimeService:GetTime().Hour else 12
        Lighting:SetEnvironment(WeatherLighting.Sample(state, progress, hour, modifiers))
    end
end

return table.freeze(WeatherLighting)
