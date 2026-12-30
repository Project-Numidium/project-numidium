local Services = Numidium.Services
local Lighting = Services.LightingService
local WeatherLighting = {}

-- These are artistic modifiers on top of the region's authored sky, sun
-- and fog colours. The game clock and weather blend are replicated already.
local profiles = {
    Clear = {
        CloudCoverage = 0.65, CloudDensity = 0.72, VolumetricFog = 0.9, SunShafts = 1, SunGlare = 0.7,
    },
    Cloudy = {
        SkyLight = 1.06, Temperature = -0.04, SunScattering = 0.84,
        CloudCoverage = 1.32, CloudDensity = 1, VolumetricFog = 1.1, SunShafts = 1.28, SunGlare = 1,
    },
    Foggy = {
        Saturation = 0.84, HeightFog = 1.75, AerialPerspective = 1.25, SunScattering = 0.5,
        CloudCoverage = 1.7, CloudDensity = 1.1, VolumetricFog = 2.1, SunShafts = 0.65, SunGlare = 0.47,
    },
    Overcast = {
        Saturation = 0.92, SkyLight = 1.14, SunScattering = 0.65, Temperature = -0.06,
        CloudCoverage = 1.95, CloudDensity = 1.35, VolumetricFog = 1.2, SunShafts = 0.6, SunGlare = 0.52,
    },
    Rain = {
        Saturation = 0.9, WaveStrength = 1.16, HeightFog = 1.26, Temperature = -0.09, Bloom = 1.12,
        CloudCoverage = 1.85, CloudDensity = 1.4, VolumetricFog = 1.36, SunShafts = 0.75, SunGlare = 0.58,
    },
    Thunderstorm = {
        Exposure = 0.95, WaveStrength = 1.32, SkyLight = 0.8, HeightFog = 1.3, Temperature = -0.12,
        CloudCoverage = 2.12, CloudDensity = 1.7, VolumetricFog = 1.6, SunShafts = 0.6, SunGlare = 0.48,
    },
    Ashstorm = {
        Saturation = 0.86, Temperature = 0.16, AerialPerspective = 0.55, HeightFog = 1.4, SkyLight = 0.75,
        CloudCoverage = 0.5, CloudDensity = 0.6, VolumetricFog = 2, SunShafts = 0.41, SunGlare = 0.38,
    },
    Blight = {
        Saturation = 0.94, Temperature = 0.11, AerialPerspective = 0.45, HeightFog = 1.5, SkyLight = 0.65,
        CloudCoverage = 0.62, CloudDensity = 0.75, VolumetricFog = 2.2, SunShafts = 0.44, SunGlare = 0.41,
    },
    Snow = {
        Exposure = 0.94, Temperature = -0.12, AerialPerspective = 1.2, Bloom = 0.77,
        CloudCoverage = 1.7, CloudDensity = 1.16, VolumetricFog = 1.5, SunShafts = 0.7, SunGlare = 0.68,
    },
    Blizzard = {
        Exposure = 0.9, Temperature = -0.16, HeightFog = 1.66, WaveStrength = 1.25, Bloom = 0.62,
        CloudCoverage = 2, CloudDensity = 1.45, VolumetricFog = 2.4, SunShafts = 0.4, SunGlare = 0.33,
    },
}
local indoor = {BounceLight = 1.12, Temperature = 0.04, Exposure = 1.05, Bloom = 0.85}
local night = {Exposure = 0.88, Temperature = -0.06, SkyLight = 0.68, Bloom = 1.38}
local damp = {Foggy = 1, Rain = 0.75, Thunderstorm = 0.85, Overcast = 0.3, Cloudy = 0.15}
local transmission = {
    Clear = 1, Cloudy = 0.88, Foggy = 0.38, Overcast = 0.32, Rain = 0.23, Thunderstorm = 0.12,
    Ashstorm = 0.15, Blight = 0.12, Snow = 0.41, Blizzard = 0.1,
}

local function Smooth(value)
    local t = math.clamp(value, 0, 1)
    return t * t * (3 - 2 * t)
end

local keys = {'Exposure', 'Saturation', 'Temperature', 'SkyLight', 'SunScattering', 'AerialPerspective', 'HeightFog',
    'WaveStrength', 'Bloom', 'CloudCoverage', 'CloudDensity', 'VolumetricFog', 'SunShafts', 'SunGlare'}

function WeatherLighting.Sample(state, progress, hour, result)
    if not state then
        return indoor
    end

    local current = profiles[state.Current.RecordId] or profiles.Clear
    local target = if state.Next then profiles[state.Next.RecordId] or profiles.Clear else current

    -- Centre the low sun bands on the authored transitions, including cycles
    -- that cross midnight. Keep a short blue hour beyond the visible disc.
    local sunrise = state.Current.SunriseHour or 6
    local sunset = state.Current.SunsetHour or 18
    local morning = math.max(0.1, state.Current.SunriseDuration or 2)
    local evening = math.max(0.1, state.Current.SunsetDuration or 2)
    local dayLength = (sunset + evening - sunrise) % 24
    local t = (hour - sunrise + 12 - dayLength / 2) % 24 - 12 + dayLength / 2
    local untilNight = dayLength - t
    local dawn = Smooth((t + 1.2) / (1.2 + 0.3 * morning)) * Smooth((morning + 1 - t) / (1 + 0.7 * morning))
    local dusk = Smooth((untilNight + 1) / (1 + 0.45 * evening))
        * Smooth((evening + 1.55 - untilNight) / (1.55 + 0.55 * evening))
    local darkness = 1 - Smooth((t + 1) / (1 + 0.65 * morning)) * Smooth((untilNight + 1) / (1 + 0.6 * evening))
    local clear = transmission[state.Current.RecordId] or 1
    local nextClear = if state.Next then transmission[state.Next.RecordId] or 1 else clear
    local sky = clear + (nextClear - clear) * progress
    local twilight = math.max(dawn, dusk) * sky

    result.Twilight = twilight
    result.TwilightWarmth = 0.58 + 0.42 * dusk
    result.NightDarkness = darkness
    result.Moonlight = darkness * sky
    result.LocalLightBoost = 0.28 + 0.72 * darkness
    result.EmissiveBoost = 1 + 0.68 * darkness
    result.BloomThreshold = 1 - 0.28 * darkness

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

    result.VolumetricFog *= 1 + 0.45 * dawn + 0.14 * dusk
    -- The same air that obscures the horizon also catches local light.
    local humidity = result.VolumetricFog
    result.LocalScattering = math.clamp((0.68 + 0.54 * darkness) * humidity, 0.35, 2.2)
    result.GroundMist = math.clamp((0.45 + dawn + 0.7 * darkness) * humidity, 0.25, 3)
    result.RiverMist = math.clamp((0.6 + dawn + 0.55 * dusk + 1.65 * darkness) * humidity, 0.25, 3)
    -- Cool air lifts banks of vapour off the water. Distinguish wet
    -- weather from dusty skies even when the distance fog is equally thick.
    local wet = damp[state.Current.RecordId] or 0
    local nextWet = if state.Next then damp[state.Next.RecordId] or 0 else wet
    local moisture = wet + (nextWet - wet) * progress
    local cooling = math.max(dawn, 0.75 * dusk, 0.85 * darkness)

    result.MistHeight = 0.55 + 0.68 * cooling + 0.46 * moisture
    result.MistCoverage = 0.47 + 0.55 * cooling + 0.7 * moisture
    result.MistTurbulence = 0.85 + 0.3 * dawn + 0.24 * moisture
    result.MistDispersion = 1.24 - 0.28 * cooling - 0.24 * moisture
    result.MistSpeed = 1.08 - 0.26 * darkness + 0.24 * moisture
    result.UnderwaterShafts = math.max(0.25, sky)
    result.SunShafts *= 1 + 0.94 * twilight
    result.SunGlare *= 1 + 0.65 * twilight
    result.SunScattering *= 1 + 0.43 * twilight
    result.CloudDensity *= 1 + 0.12 * twilight
    result.SkyLight *= 1 - 0.24 * twilight
    result.Temperature += 0.09 * twilight
    return result
end

-- Moisture belongs to the local presentation. The server supplies the weather
-- blend and simulation clock, so pausing a world also stops surface drying.
local moistureTargets = {Rain = 0.85, Thunderstorm = 1}
local moisture
local lastTime
local modifiers = {}

function WeatherLighting.Moisture(state, progress, previous, elapsed)
    local current = moistureTargets[state.Current.RecordId] or 0
    local target = if state.Next then moistureTargets[state.Next.RecordId] or 0 else current
    local amount = current + (target - current) * progress

    if not previous or elapsed < 0 then
        return amount
    end

    local seconds = if amount > previous then 8 else 72
    return amount + (previous - amount) * math.exp(-elapsed / seconds)
end

function WeatherLighting.Apply(state, progress, time)
    if Lighting then
        if not state then
            Lighting:SetEnvironment(indoor)
            return
        end

        local now = time.SimulationSeconds
        local values = WeatherLighting.Sample(state, progress, time.Hour, modifiers)

        moisture = WeatherLighting.Moisture(state, progress, moisture, now - (lastTime or now))
        lastTime = now
        values.SurfaceMoisture = moisture
        Lighting:SetEnvironment(values)
    end
end

return table.freeze(WeatherLighting)
