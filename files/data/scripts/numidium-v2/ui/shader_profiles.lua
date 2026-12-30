local Services = Numidium.Services
local Lighting = Services.LightingService
local Shaders = Services.ShaderService

local Profiles = {}
Profiles.__index = Profiles

local fields = {
    {Id = 'Twilight', Label = 'Twilight intensity', Section = 'Day & night', Environmental = true},
    {Id = 'TwilightWarmth', Label = 'Twilight warmth', Section = 'Day & night', Environmental = true},
    {Id = 'NightDarkness', Label = 'Night darkness', Section = 'Day & night', Environmental = true},
    {Id = 'Moonlight', Label = 'Moonlight', Section = 'Day & night', Environmental = true},
    {Id = 'LocalLightBoost', Label = 'Local light boost', Section = 'Day & night', Environmental = true},
    {Id = 'ShaftContrast', Label = 'Shaft contrast', Section = 'Volumes'},
    {Id = 'CloudRim', Label = 'Cloud rim light', Section = 'Clouds'},
    {Id = 'SplitTone', Label = 'Color separation', Section = 'Glow'},
    {Id = 'AdaptationLimit', Label = 'Adaptation limit', Section = 'Atmosphere', Minimum = 1, Maximum = 1.9, Default = 1.9},
    {Id = 'SunGlare', Label = 'Sun glare', Section = 'Atmosphere'},
    {Id = 'LensFlare', Label = 'Lens flare', Section = 'Atmosphere'},
    {Id = 'EyeAdaptation', Label = 'Eye adaptation', Section = 'Atmosphere'},
    {Id = 'AirScattering', Label = 'Air scattering', Section = 'Atmosphere'},
    {Id = 'VolumetricFog', Label = 'Volumetric fog', Section = 'Volumes'},
    {Id = 'SunShafts', Label = 'Sun shafts', Section = 'Volumes'},
    {Id = 'CloudShadows', Label = 'Cloud shadows', Section = 'Volumes'},
    {Id = 'CloudLighting', Label = 'Cloud lighting', Section = 'Clouds'},
    {Id = 'CloudCoverage', Label = 'Cloud coverage', Section = 'Clouds'},
    {Id = 'CloudDensity', Label = 'Cloud density', Section = 'Clouds'},
    {Id = 'CloudAltitude', Label = 'Cloud base height', Section = 'Clouds', Minimum = 2000, Maximum = 64000, Step = 500, Default = 12000},
    {Id = 'VolumeQuality', Label = 'Volume quality', Section = 'Volumes', Maximum = 4, Step = 1},
    {Id = 'Spotlights', Label = 'Spotlights', Section = 'Scattering'},
    {Id = 'SpotShadowCount', Label = 'Spot shadows', Section = 'Detail', Maximum = 2, Step = 1},
    {Id = 'LocalScattering', Label = 'Local lights', Section = 'Scattering'},
    {Id = 'VolumeShadows', Label = 'Light occlusion', Section = 'Scattering'},
    {Id = 'Anisotropy', Label = 'Anisotropy', Section = 'Atmosphere'},
    {Id = 'InteriorScattering', Label = 'Indoor haze', Section = 'Scattering'},
    {Id = 'GroundMist', Label = 'Ground mist', Section = 'Scattering'},
    {Id = 'RiverMist', Label = 'Water mist', Section = 'Mist'},
    {Id = 'MistHeight', Label = 'Mist height', Section = 'Mist'},
    {Id = 'MistTurbulence', Label = 'Mist turbulence', Section = 'Mist', Default = 0.5},
    {Id = 'MistDispersion', Label = 'Mist dispersion', Section = 'Mist', Default = 0.5},
    {Id = 'MistSpeed', Label = 'Movement speed', Section = 'Mist', Default = 0.5},
    {Id = 'MistCoverage', Label = 'Mist coverage', Section = 'Mist', Default = 0.5},
    {Id = 'MoonShafts', Label = 'Moon shafts', Section = 'Volumes'},
    {Id = 'UnderwaterShafts', Label = 'Underwater rays', Section = 'Water'},
    {Id = 'LightVolumes', Label = 'Light volumes', Section = 'Scattering'},
    {Id = 'CloudQuality', Label = '3D cloud quality', Section = 'Clouds', Maximum = 3, Step = 1},
    {Id = 'Wetness', Label = 'Rain wetness', Section = 'Materials'},
    {Id = 'Puddles', Label = 'Puddles', Section = 'Materials'},
    {Id = 'MaterialResponse', Label = 'Physical lighting', Section = 'Materials'},
    {Id = 'Parallax', Label = 'Parallax', Section = 'Materials'},
    {Id = 'LeafTransmission', Label = 'Leaf transmission', Section = 'Foliage'},
    {Id = 'WindResponse', Label = 'Wind movement', Section = 'Foliage'},
    {Id = 'FoliageLight', Label = 'Foliage lighting', Section = 'Foliage'},
    {Id = 'Reflections', Label = 'Screen reflections', Section = 'Indirect'},
    {Id = 'ReflectionProbe', Label = 'Reflection probe', Section = 'Indirect'},
    {Id = 'BounceQuality', Label = 'World bounce', Section = 'Indirect', Maximum = 3, Step = 1},
    {Id = 'IndirectLight', Label = 'Screen bounce', Section = 'Indirect'},
    {Id = 'Irradiance', Label = 'Diffuse probe', Section = 'Indirect'},
    {Id = 'TraceQuality', Label = 'Trace quality', Section = 'Indirect', Maximum = 3, Step = 1},
    {Id = 'Exposure', Label = 'Exposure', Section = 'Color', Minimum = 0.01, Maximum = 16, Step = 0.01},
    {Id = 'SkyLight', Label = 'Sky light'},
    {Id = 'SunScattering', Label = 'Sun scattering'},
    {Id = 'AmbientOcclusion', Label = 'Ambient occlusion', Section = 'Shadows'},
    {Id = 'ContactShadows', Label = 'Contact shadows', Section = 'Shadows'},
    {Id = 'ShadowSoftness', Label = 'Shadow softness', Section = 'Shadows'},
    {Id = 'Filmic', Label = 'Filmic curve', Section = 'Color'},
    {Id = 'Contrast', Label = 'Contrast', Section = 'Color', Minimum = 0.5, Maximum = 1.5, Default = 1},
    {Id = 'Saturation', Label = 'Saturation', Section = 'Color', Maximum = 2, Default = 1},
    {Id = 'Temperature', Label = 'Warmth', Section = 'Color', Minimum = -1},
    {Id = 'ShadowLift', Label = 'Shadow detail', Section = 'Color'},
    {Id = 'BounceLight', Label = 'Indirect light'},
    {Id = 'SpecularResponse', Label = 'Specular response'},
    {Id = 'AerialPerspective', Label = 'Aerial perspective'},
    {Id = 'HeightFog', Label = 'Low mist'},
    {Id = 'EmissiveBoost', Label = 'Emission boost', Section = 'Glow', Maximum = 4},
    {Id = 'Bloom', Label = 'Bloom intensity', Section = 'Glow'},
    {Id = 'BloomThreshold', Label = 'Threshold', Section = 'Glow', Maximum = 4, Default = 1},
    {Id = 'BloomRadius', Label = 'Radius', Section = 'Glow', Default = 0.5},
    {Id = 'OcclusionRadius', Label = 'AO radius', Section = 'Shadows', Maximum = 64, Step = 1},
    {Id = 'OcclusionSlices', Label = 'AO directions', Section = 'Detail', Minimum = 2, Maximum = 6, Default = 3, Step = 1},
    {Id = 'ContactLength', Label = 'Contact reach', Section = 'Shadows', Maximum = 48, Step = 1},
    {Id = 'ReflectionDetail', Label = 'Reflections', Section = 'Water', Minimum = -1, Maximum = 4, Default = -1, Step = 1},
    {Id = 'WaterAbsorption', Label = 'Absorption', Section = 'Water'},
    {Id = 'WaveStrength', Label = 'Wave strength', Section = 'Water', Maximum = 2, Default = 1},
    {Id = 'ReflectionBlur', Label = 'Reflection blur', Section = 'Water'},
    {Id = 'Underwater', Label = 'Underwater haze', Section = 'Water'},
    {Id = 'Penumbra', Label = 'Penumbra', Section = 'Shadows'},
    {Id = 'TemporalAA', Label = 'Temporal AA', Section = 'Detail'},
    {Id = 'EnvironmentBlend', Label = 'Environment', Section = 'Detail', Environmental = true},
    {Id = 'EdgeSmoothing', Label = 'Edge smoothing', Section = 'Detail'},
    {Id = 'Sharpness', Label = 'Sharpness', Section = 'Detail'},
}

local function Copy(profile)
    local effects = {}

    for i, pass in profile.Chain do
        effects[i] = {Id = pass.Id, Values = table.clone(pass.Values or {})}
    end

    return {Lighting = table.clone(profile.Lighting), Chain = effects}
end

local function Bounded(value, field)
    local n = tonumber(value)
    if not n or n ~= n then
        return field.Default
    end

    n = math.clamp(n, field.Minimum, field.Maximum)
    return if field.Integral then math.round(n) else n
end

function Profiles.new(game)
    local self = setmetatable({}, Profiles)
    local defaults = game.LightingProfile
    local chain = game.DefaultEffects or {}
    self.Default = {Lighting = defaults, Chain = chain}
    self.Enhanced = {Lighting = game.EnhancedLighting or defaults, Chain = chain}
    self.Fields = {}
    self.Slots = {}
    self.Applied = 0
    self.Effects = {}
    self.ById = {}

    for _, definition in fields do
        local field = table.clone(definition)
        field.Minimum = field.Minimum or 0
        field.Maximum = field.Maximum or 1
        field.Step = field.Step or 0.01
        field.Integral = field.Step == 1
        field.Default = defaults[field.Id] or field.Default or 0
        if field.Id == 'BounceQuality' and (defaults.WorldBounce or 0) <= 0 then
            continue
        end
        if not field.Environmental or (game.EnhancedLighting and game.EnhancedLighting.EnvironmentBlend) then
            table.insert(self.Fields, field)
        end
    end

    return self
end

-- The preset format is data only. Values are keyed by stable parameter IDs,
-- so adding a control or reordering a shader's fields preserves old profiles.
function Profiles:Encode()
    local lines = {tostring(self.Applied)}

    for index = 1, 3 do
        local slot = self.Slots[index]

        if slot then
            table.insert(lines, 'slot ' .. index)

            local function Values(values)
                local keys = {}

                for key in values do
                    table.insert(keys, key)
                end

                table.sort(keys)

                for _, key in keys do
                    table.insert(lines, string.format('%s=%.9g', key, values[key]))
                end
            end

            Values(slot.Lighting)

            for _, pass in slot.Chain do
                table.insert(lines, 'pass ' .. pass.Id)
                Values(pass.Values)
            end
        end
    end

    return table.concat(lines, '\n')
end

function Profiles:Load()
    local data = Shaders:GetPreferences() or ''
    self.Slots = {}
    self.Applied = tonumber(data:match('^([0-4])')) or 0
    local slot, values

    for line in data:gmatch('[^\n]+') do
        local index = tonumber(line:match('^slot ([1-3])$'))
        local id = line:match('^pass (.+)$')
        local key, value = line:match('^([%w_]+)=(.+)$')

        if index then
            slot = {Lighting = table.clone(self.Default.Lighting), Chain = {}}
            self.Slots[index] = slot
            values = slot.Lighting
        elseif slot and id and #slot.Chain < 8 then
            values = {}
            table.insert(slot.Chain, {Id = id, Values = values})
        elseif values and key and tonumber(value) then
            values[key] = tonumber(value)
        end
    end

    if self.Applied ~= 4 and not self.Slots[self.Applied] then
        self.Applied = 0
    end

    if self.Applied > 0 or #self.Default.Chain > 0 then
        self:Refresh()
        self:Select(self.Applied)
    end
end

function Profiles:Refresh(force)
    local list = Shaders:GetEffects(force)
    local changed = #list ~= #self.Effects
    local byId = {}

    for _, effect in list do
        local old = self.ById[effect.Id]
        byId[effect.Id] = effect
        changed = changed or not old or old.Revision ~= effect.Revision or old.Error ~= effect.Error
    end

    self.ById = byId
    self.Effects = list
    return changed
end

function Profiles:Normalize(profile)
    profile = profile or self.Edit
    local chain, used = {}, {}
    self.Missing = nil

    for _, field in self.Fields do
        profile.Lighting[field.Id] = Bounded(profile.Lighting[field.Id], field)
    end

    for _, stage in {'hdr', 'display'} do
        for _, pass in profile.Chain do
            local effect = self.ById[pass.Id]

            if not effect or not effect.Stage then
                self.Missing = pass.Id
            elseif effect.Stage == stage and not used[pass.Id] then
                local values = {}

                for _, field in effect.Parameters do
                    values[field.Id] = Bounded(pass.Values[field.Id], field)
                end

                pass.Values = values
                table.insert(chain, pass)
                used[pass.Id] = true
            end
        end
    end

    profile.Chain = chain
end

function Profiles:Select(index)
    self.Index = index
    self.Edit = Copy(if index == 4 then self.Enhanced else self.Slots[index] or self.Default)
    self:Normalize()
    self:Preview(false)
end

function Profiles:Preview(compare)
    self.Comparing = compare
    local profile = self.Edit

    if compare then
        profile = Copy(self.Default)
        self:Normalize(profile)
    end

    Shaders:SetChain(profile.Chain)
    Lighting:SetProfile(profile.Lighting)
end

function Profiles:Find(id)
    for i, pass in self.Edit.Chain do
        if pass.Id == id then
            return i, pass
        end
    end

    return nil, nil
end

function Profiles:Change()
    if self.Index == 0 or self.Index == 4 then
        self.Index = 1

        for i = 1, 3 do
            if not self.Slots[i] then
                self.Index = i
                break
            end
        end
    end

    self:Preview(false)
end

function Profiles:Toggle(effect)
    local index = self:Find(effect.Id)

    if index then
        table.remove(self.Edit.Chain, index)
    elseif not effect.Stage then
        return 'Correct the shader error before enabling it.'
    elseif #self.Edit.Chain == 8 then
        return 'Disable a pass before adding another.'
    else
        table.insert(self.Edit.Chain, {Id = effect.Id, Values = {}})
    end

    self:Normalize()
    self:Change()
end

function Profiles:Move(id, step)
    local index = self:Find(id)

    if not index then
        return
    end

    local chain = self.Edit.Chain
    local other = chain[index + step]

    if other and self.ById[id].Stage == self.ById[other.Id].Stage then
        chain[index], chain[index + step] = other, chain[index]
        self:Change()
    end
end

function Profiles:Apply()
    local oldSlot = self.Slots[self.Index]
    local previous = self.Applied
    self.Applied = self.Index

    if self.Index > 0 and self.Index < 4 then
        self.Slots[self.Index] = Copy(self.Edit)
    end

    if not Shaders:SavePreferences(self:Encode()) then
        self.Applied = previous
        self.Slots[self.Index] = oldSlot
        return false
    end

    self:Preview(false)
    return true
end

return table.freeze(Profiles)
