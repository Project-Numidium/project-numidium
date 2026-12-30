"""Exercise the shader panel, program edits and a restart in disposable game profiles."""

import argparse
import json
import math
import os
import re
from pathlib import Path
import shutil
import statistics
import struct
import subprocess
import tempfile
import time
import uuid

from test_oblivion_scene import finish_creation, prepare as prepare_prison
from test_vsg_interiors import read_frame
from test_vsg_streaming import CLIENT, prepare_snapshot


# The copy of the application entry point uses the production panel and preset controller.
DRIVER = """
local panel = Shaders.new(Game)
local lighting = Services.LightingService
local shaders = Services.ShaderService
local started = false
local frame = 0
local phase = 0
local elapsed = 0
local original = Game.LightingProfile.Exposure
local balance = 'shaders/effects/balance.nfx'
local vignette = 'shaders/effects/vignette.nfx'
local test = 'shaders/effects/fixture.nfx'
local restart = RESTART

Services.RunService.WorldEntered:Connect(function() started = true end)
Services.RunService.PreRender:Connect(function(dt)
    if not started then return end
    frame += 1
    elapsed += dt
    if elapsed > 35 then Services.MenuService.Quit() return end
    local p = panel.Profiles
    if frame == 24 then
        assert(Services.UserInputService.ReservedKeyDown)
        panel:OnKeyDown({ScanCodeName = 'F2'})
        assert(Services.UIService:IsInputCaptured())
        assert(p.ById[balance].Stage == 'hdr' and p.ById[vignette].Stage == 'display')
        assert(not p.ById['shaders/effects/other.nfx'])
        if restart == 2 then
            assert(p.Applied == 4 and p.Index == 4 and lighting:GetProfile().Bloom > 0)
            assert(p.Slots[2] and p.Slots[2].Lighting.Exposure == 2)
            p:Select(0)
            assert(p:Apply() and #p.Edit.Chain == 0 and p.Slots[2])
            assert(math.abs(lighting:GetProfile().Exposure - original) < 0.001)
            local restored = lighting:GetProfile()
            for _, key in {'Filmic', 'Bloom', 'TraceQuality', 'WindResponse', 'Spotlights', 'SpotShadowCount',
                'CloudQuality', 'VolumeQuality', 'SunGlare', 'EyeAdaptation', 'LightRadiusScale',
                'QuadraticAttenuation', 'FlickerMovement', 'WorldBounce', 'BounceQuality', 'InteriorFloor', 'BounceScattering'} do
                assert(math.abs(restored[key] - (Game.LightingProfile[key] or 0)) < 0.001, key)
            end
            panel:Close()
            print('NFX_RESTORED')
            Services.MenuService.Quit()
            return
        elseif restart == 1 then
            assert(p.Applied == 2 and #p.Edit.Chain == 2 and p.Edit.Lighting.Exposure == 2)
            assert(p.Edit.Chain[1].Values.warmth == 0.5)
            assert(p.Edit.Lighting.ReflectionDetail == 2 and p.Edit.Lighting.TemporalAA > 0)
            assert(p.Edit.Lighting.TraceQuality == 3 and p.Edit.Lighting.Parallax == 0.75)
            assert(p.Edit.Lighting.Spotlights == 0.75 and lighting:GetProfile().SpotShadowCount == 2)
            assert(p.Edit.Lighting.CloudQuality == 3 and p.Edit.Lighting.VolumeQuality == 1)
            assert(math.abs(p.Edit.Lighting.AdaptationLimit - 1.22) < 0.001)
            assert(p.Edit.Lighting.ShaftContrast == 0.5 and p.Edit.Lighting.LocalScattering == 0.5)
            assert(p.Edit.Lighting.MistHeight == 0.75 and p.Edit.Lighting.MistTurbulence == 0.5)
            assert(p.Edit.Lighting.MistDispersion == 0.25 and p.Edit.Lighting.MistSpeed == 0)
            assert(p.Edit.Lighting.MistCoverage == 1 and lighting:GetProfile().MistSpeed == 0)
            assert(p.Edit.Lighting.CloudAltitude == 18500 and p.Edit.Lighting.SunShafts == 0.75)
            assert(math.abs(p.Edit.Lighting.Bloom - Game.EnhancedLighting.Bloom) < 0.001)
            panel.Slots[5]:FireActivated()
            assert(p:Apply() and p.Applied == 4)
            panel:Close()
            print('NFX_SAVED')
            Services.MenuService.Quit()
            return
        end
        assert(p.Applied == 0 and #p.Edit.Chain == 0)
        assert(math.abs(lighting:GetProfile().Exposure - original) < 0.001)
        assert(lighting:GetProfile().Contrast == 1)
        assert(math.abs(lighting:GetProfile().Saturation - (Game.LightingProfile.Saturation or 1)) < 0.001)
        for field, bad in {Filmic = 2, Temperature = -2, Contrast = 0, Bloom = 0/0, EmissiveBoost = 5,
            ReflectionDetail = 1.5, OcclusionSlices = 7, TemporalAA = 2, Sharpness = -1, WaterAbsorption = 1.1,
            InteriorReach = 0, InteriorFill = 4, InteriorFloor = -1, WorldBounce = 3.1, BounceScattering = 2, BounceQuality = 1.5,
            LightRadiusScale = 0.5, QuadraticAttenuation = -1, FlickerMovement = 1025,
            Spotlights = 2, SpotShadowCount = 1.5,
            CloudQuality = 1.5, VolumeQuality = 5, CloudAltitude = 0, SunGlare = -1, EyeAdaptation = 1.5,
            CloudCoverage = 1.1, SunShafts = 2, VolumetricFog = 0/0, LensFlare = -1,
            TraceQuality = 2.5, Reflections = -1, IndirectLight = 2, Irradiance = 0/0, ReflectionProbe = 2,
            Twilight = -1, TwilightWarmth = 1.2, NightDarkness = 0/0, Moonlight = 2, LocalLightBoost = -1,
            ShaftContrast = 1.1, CloudRim = -1, SplitTone = 2, AdaptationLimit = 0.8,
            LocalScattering = -1, GroundMist = 2, RiverMist = 0/0, Anisotropy = 1.1, LightVolumes = 10,
            MistHeight = -1, MistTurbulence = 2, MistDispersion = 0/0, MistSpeed = -1, MistCoverage = 2,
            VolumeShadows = -1, InteriorScattering = 2, MoonShafts = -2, UnderwaterShafts = 5,
            Wetness = -1, Puddles = 2, MaterialResponse = 2, Parallax = -1,
            FoliageLight = -1, WindResponse = 2, LeafTransmission = -1} do
            local invalid = table.clone(Game.EnhancedLighting)
            invalid[field] = bad
            assert(not pcall(function() lighting:SetProfile(invalid) end))
        end
    elseif frame == 40 then
        panel.Slots[5]:FireActivated()
        for field, value in Game.EnhancedLighting do
            assert(math.abs(lighting:GetProfile()[field] - value) < 0.001, field)
        end
        local base = lighting:GetProfile()
        for _, key in {'InteriorReach', 'InteriorFill'} do
            assert(math.abs(base[key] - (Game.EnhancedLighting[key] or 1)) < 0.001, key)
        end
        local rows = {}
        for _, field in p.Fields do
            local section = field.Section or 'Lighting'
            rows[section] = (rows[section] or 0) + 1
            assert(rows[section] <= 6 and panel.Tabs[section], section)
        end
        assert(rows.Mist == 6)
        for _, key in {'MistHeight', 'MistTurbulence', 'MistDispersion', 'MistSpeed', 'MistCoverage'} do
            assert(not pcall(function() lighting:SetEnvironment({[key] = 5}) end))
            lighting:SetEnvironment({[key] = 0.5})
            local scale = 1 - 0.5 * base.EnvironmentBlend
            assert(math.abs(lighting:GetResolvedProfile()[key] - base[key] * scale) < 0.001)
        end
        lighting:SetEnvironment(nil)
        local v = Numidium.Vector3.new
        local spot = {Model = 'L/Lamp.nif', Type = 'Spot', Direction = v(0, 0, -2)}
        lighting:SetLightOverrides({spot, {Type = 'Point', RecordId = 'exception'}})
        for field, bad in {RecordId = 'both', Type = 'Bad', Direction = v(0, 0, 0), InnerAngle = 60,
            OuterAngle = 90, AmbientSpill = -1, Intensity = 0/0, CastShadows = 1} do
            local invalid = table.clone(spot)
            invalid[field] = bad
            assert(not pcall(function() lighting:SetLightOverrides({invalid}) end), field)
        end
        assert(not pcall(function()
            lighting:SetLightOverrides({spot, {Type = 'Point', Model = 'Meshes/l/lamp.nif'}})
        end))
        assert(not pcall(function() lighting:SetLightOverrides(table.create(257, spot)) end))
        lighting:SetLightOverrides(nil)
        lighting:SetLightOverrides(Game.LightOverrides)
        assert(Game.EnhancedLighting.Spotlights == 1)
        assert(lighting:GetProfile().QuadraticAttenuation == (Game.LightingProfile.QuadraticAttenuation or 0))
        local volume = {Start = v(1, 2, 3), Finish = v(1, 2, 3), Radius = 50, Color = v(1, 0.7, 0.1), Density = 0.4}
        lighting:SetLightVolumes({volume})
        assert(not pcall(function() lighting:SetLightVolumes(table.create(9, volume)) end))
        volume.Radius = 0
        assert(not pcall(function() lighting:SetLightVolumes({volume}) end))
        volume.Radius = 40
        volume.Color = v(-1, 0, 1)
        assert(not pcall(function() lighting:SetLightVolumes({volume}) end))
        lighting:SetLightVolumes(nil)
        assert(not pcall(function() lighting:SetEnvironment({GroundMist = -1}) end))
        assert(not pcall(function() lighting:SetEnvironment({Twilight = 2}) end))
        assert(not pcall(function() lighting:SetEnvironment({Moonlight = -1}) end))
        assert(not pcall(function() lighting:SetEnvironment({Exposure = -1}) end))
        assert(not pcall(function() lighting:SetFoliagePatterns({''}) end))
        assert(not pcall(function() lighting:SetEnvironment({SurfaceMoisture = 1.1}) end))
        lighting:SetEnvironment({SurfaceMoisture = 0.5})
        assert(math.abs(lighting:GetResolvedProfile().Wetness - base.Wetness * 0.5) < 0.001)
        lighting:SetEnvironment(nil)
        assert(lighting:GetResolvedProfile().Wetness == 0)
        assert(base.TemporalAA > 0 and base.Penumbra > 0)
        if Game.EnhancedLighting.EnvironmentBlend then
            local weather = require('scripts.numidium-v2.morrowind.weather_lighting')
            local state = {Current = {RecordId = 'Clear'}, Next = {RecordId = 'Foggy'}}
            local rain = {Current = {RecordId = 'Rain'}, Next = {RecordId = 'Thunderstorm'}}
            assert(math.abs(weather.Moisture(rain, 0.5, nil, 0) - 0.925) < 0.001)
            local wet = weather.Moisture(rain, 1, 0, 8)
            assert(wet > 0.63 and wet < 0.64)
            assert(weather.Moisture(state, 1, wet, 0) == wet)
            assert(weather.Moisture(state, 1, wet, -1) == 0)
            assert(weather.Moisture(state, 1, wet, 8) > 0.55)
            assert(weather.Moisture(state, 1, wet, 72) < 0.24)
            local day = weather.Sample(state, 0, 12, {})
            local midnight = weather.Sample(state, 0, 0, {})
            local dawn = weather.Sample(state, 0, 6.6, {})
            local dusk = weather.Sample(state, 0, 19.1, {})
            assert(day.Twilight == 0 and day.NightDarkness == 0)
            assert(midnight.NightDarkness == 1 and midnight.Exposure < day.Exposure)
            assert(midnight.RiverMist > day.RiverMist and midnight.LocalScattering > day.LocalScattering)
            assert(dawn.MistHeight > day.MistHeight and dusk.MistCoverage > day.MistCoverage)
            assert(midnight.MistSpeed < day.MistSpeed and midnight.MistDispersion < day.MistDispersion)
            local damp = weather.Sample(state, 1, 12, {})
            local mixed = weather.Sample(state, 0.5, 12, {})
            assert(day.MistCoverage < mixed.MistCoverage and mixed.MistCoverage < damp.MistCoverage)
            assert(damp.MistTurbulence > day.MistTurbulence)
            assert(midnight.Moonlight > 0 and midnight.LocalLightBoost > day.LocalLightBoost)
            assert(dawn.Twilight > 0.95 and dusk.Twilight > 0.95 and dawn.TwilightWarmth < dusk.TwilightWarmth)
            assert(weather.Sample(state, 1, 19.1, {}).Twilight < dusk.Twilight)
            local shifted = {Current = {RecordId = 'Clear', SunriseHour = 9, SunsetHour = 21}}
            assert(weather.Sample(shifted, 0, 9.6, {}).Twilight > 0.95)
            lighting:SetEnvironment(midnight)
            assert(lighting:GetResolvedProfile().NightDarkness == base.NightDarkness)
            assert(lighting:GetResolvedProfile().EmissiveBoost > base.EmissiveBoost)
            lighting:SetEnvironment(weather.Sample(nil, 0, 0, {}))
            assert(lighting:GetResolvedProfile().NightDarkness == 0)
            assert(lighting:GetResolvedProfile().LocalLightBoost == 0)
            local fog = weather.Sample(state, 0.5, 12, {})
            assert(math.abs(fog.HeightFog - 1.375) < 0.001)
            assert(math.abs(fog.CloudCoverage - 1.175) < 0.001)
            assert(math.abs(fog.VolumetricFog - 1.5) < 0.001)
            assert(weather.Sample(state, 0.5, 6, {}).VolumetricFog > fog.VolumetricFog)
            assert(weather.Sample(state, 0, 0, {}).Temperature < 0)
            assert(weather.Sample(nil, 0, 12, {}).BounceLight > 1)
            for _, id in {'Rain', 'Cloudy', 'Ashstorm', 'Overcast', 'Blight', 'Thunderstorm', 'Snow', 'Blizzard'} do
                state.Next.RecordId = id
                lighting:SetEnvironment(weather.Sample(state, 1, 12, {}))
            end
            lighting:SetEnvironment(fog)
            assert(math.abs(lighting:GetResolvedProfile().HeightFog - base.HeightFog * 1.375) < 0.001)
            assert(lighting:GetProfile().HeightFog == base.HeightFog)
            assert(math.abs(lighting:GetResolvedProfile().CloudCoverage - base.CloudCoverage * 1.175) < 0.001)
            assert(not pcall(function() lighting:SetEnvironment({CloudDensity = 5}) end))
            p:Preview(true)
            assert(lighting:GetResolvedProfile().HeightFog == 0)
            p:Preview(false)
            lighting:SetEnvironment(nil)
        else
            assert(lighting:GetResolvedProfile().EnvironmentBlend == 0)
        end
        panel.Tabs.Color:FireActivated()
    elseif frame == 42 and panel.Tabs['Day & night'] then
        panel.Tabs['Day & night']:FireActivated()
    elseif frame == 44 then
        panel.Tabs.Atmosphere:FireActivated()
    elseif frame == 47 then
        panel.Tabs.Volumes:FireActivated()
    elseif frame == 49 then
        panel.Tabs.Scattering:FireActivated()
    elseif frame == 50 then
        panel.Tabs.Shadows:FireActivated()
    elseif frame == 63 then
        panel.Tabs.Water:FireActivated()
    elseif frame == 66 then
        panel.Tabs.Mist:FireActivated()
        assert(panel.Section == 'Mist')
    elseif frame == 70 then
        panel.Tabs.Clouds:FireActivated()
    elseif frame == 74 then
        panel.Tabs.Materials:FireActivated()
    elseif frame == 78 then
        panel.Tabs.Foliage:FireActivated()
    elseif frame == 82 then
        panel.Tabs.Indirect:FireActivated()
    elseif frame == 90 then
        panel.Tabs.Detail:FireActivated()
    elseif frame == 92 then
        panel.Tabs.Glow:FireActivated()
    elseif frame == 105 then
        p:Change()
        assert(p.Index == 1 and not p.Slots[1])
        assert(p:Apply())
        panel.Slots[3]:FireActivated()
        assert(p.Index == 2)
        p.Edit.Lighting = table.clone(Game.EnhancedLighting)
        p:Toggle(p.ById[vignette])
        p:Toggle(p.ById[balance])
        assert(p.Edit.Chain[1].Id == balance)
        p.Edit.Chain[1].Values.warmth = 0.5
        p.Edit.Lighting.Exposure = 2
        p.Edit.Lighting.TraceQuality = 3
        p.Edit.Lighting.Parallax = 0.75
        p.Edit.Lighting.Spotlights = 0.75
        p.Edit.Lighting.SpotShadowCount = 2
        p.Edit.Lighting.VolumeQuality = 1
        p.Edit.Lighting.LocalScattering = 0.5
        p.Edit.Lighting.MistHeight = 0.75
        p.Edit.Lighting.MistTurbulence = 0.5
        p.Edit.Lighting.MistDispersion = 0.25
        p.Edit.Lighting.MistSpeed = 0
        p.Edit.Lighting.MistCoverage = 1
        p.Edit.Lighting.CloudQuality = 3
        p.Edit.Lighting.CloudAltitude = 18500
        p.Edit.Lighting.SunShafts = 0.75
        p.Edit.Lighting.ShaftContrast = 0.5
        p.Edit.Lighting.AdaptationLimit = 1.22
        p:Change()
        assert(p:Apply())
        panel.Tabs.Effects:FireActivated()
        assert(not pcall(function() shaders:SetChain({{Id = vignette}, {Id = balance}}) end))
        assert(not pcall(function() shaders:SetChain({{Id = balance, Values = {warmth = 10}}}) end))
    elseif frame == 185 then
        local total, passes = shaders:GetTimings()
        if total then assert(#passes == 2) end
        print('NFX_TIMINGS',total,passes[1],passes[2])
        panel.Compare:FireActivated()
        assert(math.abs(lighting:GetProfile().Bloom - (Game.LightingProfile.Bloom or 0)) < 0.001)
        assert(p.Comparing and math.abs(lighting:GetProfile().Exposure - original) < 0.001)
    elseif frame == 211 then
        panel.Compare:FireActivated()
        assert(not p.Comparing and lighting:GetProfile().Exposure == 2)
        p:Toggle(p.ById[test])
        p:Move(test, -1)
        assert(p.Edit.Chain[2].Id == test)
        p:Move(test, 1)
        assert(p.Edit.Chain[3].Id == test)
        print('NFX_EDIT')
        phase = 1
    elseif phase == 1 and p.ById[test].Error then
        assert(p.ById[test].Stage == 'display' and #p.Edit.Chain == 3)
        print('NFX_REJECTED')
        phase = 2
    elseif phase == 2 and not p.ById[test].Error and p.ById[test].Revision == 2 then
        assert(#p.Edit.Chain == 3)
        phase = 3
        frame = 300
    elseif phase == 3 and frame > 315 then
        panel:OnKeyDown({ScanCodeName = 'F2'})
        assert(not panel.Root and #p.Edit.Chain == 2)
        print('NFX_PASSED')
        Services.MenuService.Quit()
    end
end)
"""

BENCHMARK = """
Shaders.new(Game)
local shaders = Services.ShaderService
local monitor = Services.PerformanceService
local block = 0
local elapsed = 0
local effects = {{Id = 'shaders/effects/balance.nfx'}, {Id = 'shaders/effects/vignette.nfx'}}

Services.RunService.WorldEntered:Connect(function()
    shaders:GetEffects()
    shaders:SetProfiling(true)
    monitor:SetMonitoring(true, false, false)
    block = 1
end)
Services.RunService.PreRender:Connect(function(dt)
    if block == 0 then return end
    elapsed += dt
    if elapsed > 5 then
        block += 1
        elapsed = 0
        if block == 5 then
            print('NFX_DONE')
            Services.MenuService.Quit()
            return
        end
        local active = block == 2 or block == 3
        if ENHANCED then
            Services.LightingService:SetProfile(if active then Game.EnhancedLighting else Game.LightingProfile)
        else
            shaders:SetChain(if active then effects else {})
        end
    elseif elapsed >= 2 then
        local gpu, passes = shaders:GetTimings()
        local frames = monitor:GetSnapshot().FrameTimes
        if gpu and #frames > 0 then
            print('NFX_SAMPLE',block,frames[#frames],gpu,passes[1] or 0,passes[2] or 0)
        end
    end
end)
"""


CAPTURE = """
local panel = Shaders.new(Game)
local frame = 0
Services.RunService.PreRender:Connect(function()
    if not panel.Ready then return end
    frame += 1
    if frame == 120 then
        panel.Profiles:Select(4)
    elseif frame == 240 then
        panel.Profiles:Select(0)
    elseif frame == 330 then
        print('NFX_CAPTURED')
        Services.MenuService.Quit()
    end
end)
"""


# Pause the world while the renderer continues to advance its sample sequence.
PAUSE_WORLD = """
local paused
local frames = 0
Numidium.Services.RunService.PreRender:Connect(function()
    frames += 1
    if frames == 45 then
        paused = Numidium.Services.TimeService:Pause()
        print('NFX_PAUSED')
    end
end)
"""

# Advance an isolated copy of FPSTest to midnight, then freeze the same
# doorway for the point, cone, shadow and restored Default captures.
MIDNIGHT = """
local services = Numidium.Services
local done = false
services.RunService.Heartbeat:Connect(function()
    if done or not services.PlayerService:GetPlayers()[1] then return end
    done = true
    local time = services.TimeService
    assert(time:PassTime('Travel', (24 - time:GetTime().Hour) % 24))
    assert(time:GetTime().Hour < 0.1)
    print('NFX_MIDNIGHT')
end)
"""

SPOTLIGHTS = """
local panel = Shaders.new(Game)
local lighting = Services.LightingService
local profile = table.clone(Game.EnhancedLighting)
local frame = 0
Services.RunService.PreRender:Connect(function()
    if not panel.Ready then return end
    frame += 1
    if frame == 10 then
        profile.Spotlights = 0
        lighting:SetProfile(profile)
    elseif frame == 210 then
        lighting:SetProfile(Game.EnhancedLighting)
    elseif frame == 340 then
        profile.Spotlights = 1
        profile.SpotShadowCount = 0
        lighting:SetProfile(profile)
    elseif frame == 460 then
        -- Persist Enhanced, then reload through the same path as the pause menu.
        panel.Profiles:Select(4)
        assert(panel.Profiles:Apply())
    elseif frame == 690 then
        assert(panel.Profiles.Applied == 4 and lighting:GetProfile().Spotlights == 1)
        lighting:SetProfile(Game.LightingProfile)
    elseif frame == 800 then
        lighting:SetLightOverrides(nil)
    elseif frame == 910 then
        print('NFX_CAPTURED')
        Services.MenuService.Quit()
    end
end)
"""

# A paused view of Balmora isolates the packed material and shelter passes.
MATERIALS = """
local panel = Shaders.new(Game)
local lighting = Services.LightingService
local profile = table.clone(Game.EnhancedLighting)
profile.EyeAdaptation = 0
profile.Parallax = 0
profile.TraceQuality = 2
local frame = 0
Services.RunService.PreRender:Connect(function()
    if not panel.Ready then return end
    frame += 1
    if frame == 10 then
        lighting:SetProfile(profile)
    elseif frame == 105 then
        profile.Parallax = 1
        lighting:SetProfile(profile)
    elseif frame == 325 then
        lighting:SetProfile(Game.LightingProfile)
    elseif frame == 365 then
        print('NFX_CAPTURED')
        Services.MenuService.Quit()
    end
    lighting:SetEnvironment({SurfaceMoisture = if frame >= 220 and frame < 325 then 1 else 0})
end)
"""


# Compare Enhanced with each suspect effect disabled separately, at fixed exposure.
BOUNCE = """
local panel = Shaders.new(Game)
local lighting = Services.LightingService
local profile = table.clone(Game.LightingProfile)
profile.EyeAdaptation = 0
local frame = 0
local tiers = {0, 1, 2, 3, 0}
local monitor = Services.PerformanceService
monitor:SetMonitoring(true, false, false)
Services.RunService.PreRender:Connect(function()
    if not panel.Ready then return end
    frame += 1
    if frame < 500 then
        if frame % 100 == 10 then
            local tier = tiers[1 + math.floor(frame / 100)]
            profile.BounceQuality = tier
            lighting:SetProfile(profile)
            assert(lighting:GetProfile().BounceQuality == tier)
        end
        return
    end
    -- Repeat the quality sweep backwards to reduce warm-up bias. Change only
    -- the radius on the second half of each block so every field must update.
    local block = math.floor((frame - 500) / 400)
    local offset = (frame - 500) % 400
    if block == 8 then
        print('NFX_CAPTURED')
        Services.MenuService.Quit()
        return
    end
    if offset == 0 or offset >= 200 then
        profile.BounceQuality = if block < 4 then block else 7 - block
        local delta = if offset >= 200 then math.sin(offset * 0.08) * 0.15 else 0
        if Game.LightingProfile.InteriorReach then
            profile.InteriorReach = Game.LightingProfile.InteriorReach + delta
        else
            profile.LightRadiusScale = 1.5 + delta
        end
        lighting:SetProfile(profile)
    end
    if offset % 200 >= 70 then
        local times = monitor:GetSnapshot().FrameTimes
        if #times > 0 then
            print('BOUNCE_FRAME', profile.BounceQuality, if offset < 200 then 'fixed' else 'moving', times[#times])
        end
    end
end)
"""


def check_bounce(profile, text):
    caches = {int(n): int(b) for n, b in re.findall(r"VSG GI cache: rays=(\d+) bytes=(\d+)", text)}
    if sorted(caches) != [16, 32, 64] or not caches[16] < caches[32] < caches[64]:
        raise SystemExit(f"Missing tier-specific GI caches in {profile}")
    outside = profile.name == "morrowind"
    if outside and "VSG terrain:" not in text:
        raise SystemExit(f"Expected exterior terrain in {profile}")
    sizes = (128, 96, 64) if outside else (64, 48, 32)
    if "NFX_PAUSED" not in text or not all(f"spacing={size} " in text for size in sizes):
        raise SystemExit(f"Missing world-space quality tiers in {profile}")
    rows = re.findall(r"BOUNCE_FRAME\s+(\d)\s+(\w+)\s+([0-9.e+-]+)", text)
    for tier in "0123":
        summary = []
        for case in ("fixed", "moving"):
            samples = [float(t) for quality, mode, t in rows if quality == tier and mode == case]
            if len(samples) < 240:
                raise SystemExit(f"Missing {case} frame times for tier {tier} in {profile}")
            summary.append(f"{case} {statistics.median(samples):.3f}/{statistics.quantiles(samples, n=100)[94]:.3f}")
        print("Tier", tier, "frame median/p95 ms", *summary)
    captures = []
    for frame in (85, 185, 285, 385, 485):
        width, height, rgb = read_frame(next(profile.rglob(f"vsg-ui-{frame}.bmp")))
        captures.append(b"".join(rgb(x, y) for x in range(0, width, 6) for y in range(0, height, 6)))
    change = [statistics.mean(abs(x - y) for x, y in zip(captures[0], image, strict=True))
              for image in captures[1:]]
    print("Bounce low, medium, high and off mean absolute channel change", *[round(d, 3) for d in change])
    if min(change[:3]) < 0.1 or change[3] > 0.1:
        raise SystemExit(f"No diffuse response or stale light after disabling bounce in {profile}")


ISOLATE = """
local restoreFrame = if CHECK_MIST then 415 else 325
local panel = Shaders.new(Game)
local lighting = Services.LightingService
local profile = table.clone(Game.EnhancedLighting)
profile.EyeAdaptation = 0
local frame = 0
Services.RunService.PreRender:Connect(function()
    if not panel.Ready then return end
    frame += 1
    if frame == 10 then
        lighting:SetProfile(profile)
    elseif frame == 105 then
        profile.FIRST_SETTING = 0
        lighting:SetProfile(profile)
    elseif frame == 225 then
        profile.FIRST_SETTING = Game.EnhancedLighting.FIRST_SETTING
        profile.SECOND_SETTING = 0
        lighting:SetProfile(profile)
    elseif frame == 325 and CHECK_MIST then
        profile.RiverMist = Game.EnhancedLighting.RiverMist
        profile.MistHeight = 0
        lighting:SetProfile(profile)
    elseif frame == restoreFrame then
        lighting:SetProfile(Game.LightingProfile)
    elseif frame == restoreFrame + 40 then
        print('NFX_CAPTURED')
        Services.MenuService.Quit()
    end
end)
"""


def check_transparency(profile):
    # InteriorLeaves and InteriorTapestry frame matte objects against dark backgrounds.
    # A broken coverage mask produces a bright silhouette when reflections are active.
    def sample(frame):
        width, height, rgb = read_frame(next(profile.rglob(f"vsg-ui-{frame}.bmp")))
        return b"".join(rgb(x, y) for y in range(0, height, 4) for x in range(width // 3, 2 * width // 3, 4))

    enhanced = sample(85)
    if max(enhanced) - min(enhanced) < 32:
        raise SystemExit(f"Expected a visible subject in the centre of the frame. See {profile}")
    for name, frame in (("probe", 205), ("screen reflections", 305)):
        # Ignore isolated bright pixels. The broken mask lights up entire transparent patches.
        changes = [a - b for a, b in zip(enhanced, sample(frame), strict=True)]
        gain = statistics.quantiles(changes, n=200)[-1]
        print(name, "p99.5 channel gain", round(gain, 2))
        if gain > 24:
            raise SystemExit(f"Excessive {name} on transparent geometry. See {profile}")


def check_water_edge(profile):
    # WaterEdge frames a dark reflected wall above a strip of reflected sky.
    # The wall should reach the left edge with and without waves or blur.
    for name, frame in (("Enhanced", 85), ("no blur", 205), ("no waves", 305)):
        width, height, rgb = read_frame(next(profile.rglob(f"vsg-ui-{frame}.bmp")))

        def strip(left, top, bottom):
            return statistics.mean(c for x in range(left, left + max(1, width // 240))
                                   for y in range(round(top * height), round(bottom * height)) for c in rgb(x, y))

        edge = strip(0, .585, .748)
        wall = strip(width // 40, .585, .748)
        sky = strip(width // 40, .843, .907)
        print("WaterEdge", name, "edge, wall and sky", round(edge, 2), round(wall, 2), round(sky, 2))
        if sky - wall < 12:
            raise SystemExit(f"Expected the reflected wall and sky in WaterEdge. Check the save and FOV in {profile}")
        if abs(edge - wall) > 8:
            raise SystemExit(f"Water reflection discontinuity at the left edge with {name}. See {profile}")


def check_mist(profile):
    # WaterEdge aimed across the river. Compare identical paused frames with
    # ground mist or river mist removed, keeping the rest of Enhanced active.
    def sample(frame):
        width, height, rgb = read_frame(next(profile.rglob(f"vsg-ui-{frame}.bmp")))

        # Remove the broad brightness gradient. A displaced copy of the
        # walkway creates a narrow horizontal rim on the wall above it.
        step = max(1, round(.01 * height))
        wall = [(sum(rgb(x, y)) - .5 * (sum(rgb(x, y - step)) + sum(rgb(x, y + step)))) / 3
                for y in range(round(.555 * height), round(.606 * height), 2)
                for x in range(round(.275 * width), round(.415 * width), 2)]
        columns = range(round(.09 * width), round(.43 * width), 2)
        river = statistics.mean(sum(rgb(x, y)) / 3 for y in range(round(.86 * height), round(.94 * height), 2)
                                for x in columns)
        bank = [sum(rgb(x, y)) / 3 for y in range(round(.75 * height), round(.86 * height), 2) for x in columns]
        return wall, river, bank

    wall, water, bank = sample(85)
    no_ground, _, _ = sample(205)
    _, no_river, _ = sample(305)
    _, _, low = sample(395)
    ghost = statistics.quantiles([abs(a - b) for a, b in zip(wall, no_ground, strict=True)], n=20)[-1]
    gain = water - no_river
    # A uniform brightness adjustment cannot produce the wisps' spatial contrast.
    variation = statistics.pstdev(a - b for a, b in zip(bank, low, strict=True))
    print("WaterEdge displaced rim p95, river lift, wisp variation", round(ghost, 2), round(gain, 2), round(variation, 2))
    if variation < 2:
        raise SystemExit(f"Expected distinct wisps above the low water layer. See {profile}")
    if ghost > 6 or gain < 6:
        raise SystemExit(f"Displaced ground haze or missing water mist. See {profile}")


def check_volumes(profile):
    # The same paused scene, exposure and light list, first lit, then without
    # local in-scattering, then with local scattering but no occlusion.
    def sample(frame):
        width, height, rgb = read_frame(next(profile.rglob(f"vsg-ui-{frame}.bmp")))
        return b"".join(rgb(x, y) for y in range(0, height, 3) for x in range(0, width, 3))

    lit, dark, clear = map(sample, (85, 205, 305))
    gains = [a - b for a, b in zip(lit, dark, strict=True)]
    losses = [a - b for a, b in zip(clear, lit, strict=True)]
    gain = statistics.quantiles(gains, n=100)[-1]
    shadow = statistics.quantiles(losses, n=1000)[-1]
    print(profile.name, "volumetric light p99", gain, "occlusion p99.9", shadow)
    if gain < 2 or statistics.mean(gains) <= 0:
        raise SystemExit(f"Expected a visible local scattering contribution. See {profile}")
    if profile.name == "oblivion" and (shadow < 1 or statistics.mean(losses) <= 0):
        raise SystemExit(f"Expected occlusion between the daylight source and the prison walls. See {profile}")


def check_spotlights(profile, text):
    setup = text.partition("VSG captured UI frame 195")[0]
    if ("NFX_MIDNIGHT" not in setup or "NFX_PAUSED" not in setup or "spotShadows=1" not in text
            or not re.search(r"VSG spotlight fixtures: [1-9]", text)):
        raise SystemExit(f"Missing midnight, pause, placed lanterns or shadow pass. See {profile}")

    def capture(frame):
        return next(profile.rglob(f"vsg-ui-{frame}.bmp"))

    reloaded = text.partition("VSG captured UI frame 440")[2].partition("STREAM_START")[2]
    reloaded = reloaded.partition("VSG captured UI frame 665")[0]
    if ("NFX_MIDNIGHT" not in reloaded or "NFX_PAUSED" not in reloaded
            or "spotShadows=1" not in reloaded or not re.search(r"VSG spotlight fixtures: [1-9]", reloaded)):
        raise SystemExit(f"Missing spotlights after in-game reload. See {profile}")

    # The HUD fades the cell name above the minimap on wall-clock time.
    width, height, installed = read_frame(capture(785))
    _, _, cleared = read_frame(capture(895))
    if any(installed(x, y) != cleared(x, y) for y in range(height)
           for x in range(width if y < height * .85 else int(width * .9))):
        raise SystemExit(f"Light overrides changed Default. See {profile}")

    # FPSTest frames a street lantern on the left bank. Its shade should
    # reduce light above the housing and concentrate light on the steps.
    def region(frame, left, top, right, bottom):
        width, height, rgb = read_frame(capture(frame))
        return [rgb(round(width / 2 + (x - 960) * height / 1009), round(y * height / 1009))[0]
                for y in range(top, bottom, 2) for x in range(left, right, 2)]

    def delta(bounds, previous, current=440):
        return [a - b for a, b in zip(region(current, *bounds), region(previous, *bounds), strict=True)]

    above = (610, 560, 690, 588)
    wall = statistics.mean(delta(above, 195))
    steps = statistics.mean(delta((594, 772, 668, 807), 195))
    shadow = statistics.quantiles(delta((550, 640, 740, 840), 325), n=100)[-1]
    print("Balmora midnight red channel changes", round(wall, 2), round(steps, 2), "shadow p99", shadow)
    if wall > -5 or steps < 3 or shadow < 4:
        raise SystemExit(f"Expected a downward cone and a cast shadow in FPSTest. See {profile}")
    if statistics.mean(delta(above, 195, 665)) > -5:
        raise SystemExit(f"Reloaded lantern reverted to point lighting. See {profile}")


def check_lanterns(profile):
    # Regions relative to the centre and height of the Lanterns save's 1920x1009 view.
    def red_channel(frame):
        width, height, rgb = read_frame(next(profile.rglob(f"vsg-ui-{frame}.bmp")))
        return lambda x, y: rgb(round(width / 2 + (x - 960) * height / 1009), round(y * height / 1009))[0]

    enhanced, no_bounce, no_contact = map(red_channel, (85, 205, 305))

    def columns(reference, left, right, top, bottom):
        return [statistics.mean(enhanced(x, y) - reference(x, y) for y in range(top, bottom))
                for x in range(left, right)]

    # Subtraction removes the wall texture. A displaced lantern leaves a pair of
    # sharp edges, while undersampled shadows leave repeated narrow dark stripes.
    def roughness(values, step):
        return statistics.mean(abs(a - 2 * b + c)
                               for a, b, c in zip(values, values[step:], values[2 * step:]))

    if statistics.mean(enhanced(x, 302) for x in range(1075, 1128)) < 160:
        raise SystemExit(f"Expected the illuminated lantern in view. Check the save and FOV in {profile}")
    ghost = roughness(columns(no_bounce, 850, 955, 370, 485), 4)
    shadow = columns(no_contact, 1000, 1070, 680, 840)
    bands = roughness(shadow, 2)
    bounce = statistics.mean(columns(no_bounce, 1010, 1050, 260, 360))
    print("Lanterns edge and band scores", round(ghost, 3), round(bands, 3),
          "local bounce and contact", round(bounce, 3), round(min(shadow), 3))
    if bounce < 1 or min(shadow) > -1:
        raise SystemExit(f"Missing local bounce or contact shading. See {profile}")
    if ghost > 1 or bands > .7:
        raise SystemExit(f"Displaced light or banded contact shadows. See {profile}")


def add_material_fixture(profile):
    # Linear RGBA DDS with alternating metal strips and an independent relief pattern.
    textures = profile / "data/textures"
    textures.mkdir(exist_ok=True)
    header = struct.pack("<4s31I", b"DDS ", 124, 0x100f, 64, 64, 256, 0, 0, *([0] * 11),
                         32, 65, 0, 32, 0xff, 0xff00, 0xff0000, 0xff000000, 0x1000, 0, 0, 0, 0)
    pixels = bytes(v for y in range(64) for x in range(64)
                   for v in (255, 55, 208 if x % 16 < 8 else 0, int(125 + 110 * math.sin(x*.39) * math.sin(y*.39))))
    for name in ("wall2_01", "wall2_02", "wall2_03", "topedge_01", "topedge_02", "sideedge_01", "door_01"):
        (textures / f"tx_hlaalu_{name}_ormh.dds").write_bytes(header + pixels)


STABILITY_FRAMES = range(75, 85)
STABILITY = """
local panel = Shaders.new(Game)
local frames = 0
Services.RunService.PreRender:Connect(function()
    if not panel.Ready then return end
    frames += 1
    if frames == 5 then
        panel.Profiles:Select(4)
    elseif frames == 110 then
        print('NFX_CAPTURED')
        Services.MenuService.Quit()
    end
end)
"""


def check_stability(profile):
    # Cover a full eight-position jitter cycle, including the wrap to its first sample.
    samples = []
    for n in STABILITY_FRAMES:
        width, height, rgb = read_frame(next(profile.rglob(f"vsg-ui-{n}.bmp")))
        samples.append(b"".join(rgb(x, y) for y in range(3, height, 6) for x in range(3, width, 6)))
    ranges = [max(channel) - min(channel) for channel in zip(*samples, strict=True)]
    tail = statistics.quantiles(ranges, n=100)[98]
    print(profile.name, "stationary channel range, mean", round(statistics.mean(ranges), 3), "p99", tail)
    if max(samples[0]) - min(samples[0]) < 16:
        raise SystemExit(f"Choose a scene with visible contrast. See {profile}")
    if tail > 8:
        raise SystemExit(f"Excessive temporal variation in paused scene. See {profile}")


def benchmark(command, profile, env, entry, source, enhanced):
    driver = BENCHMARK.replace("ENHANCED", str(enhanced).lower())
    entry.write_text(source.replace("Shaders.new(Game)", driver), encoding="utf8")
    log = profile / "benchmark.log"
    env.pop("NUMIDIUM_VSG_CAPTURE_FRAMES")
    with log.open("w", encoding="utf8") as stream:
        subprocess.run(command, cwd=profile, env=env, stdout=stream, stderr=subprocess.STDOUT, timeout=120, check=True)
    text = log.read_text(encoding="utf8", errors="replace")
    rows = [line.split("NFX_SAMPLE\t")[1].split() for line in text.splitlines() if "NFX_SAMPLE\t" in line]
    if "NFX_DONE" not in text or " E] " in text or set(row[0] for row in rows) != set("1234"):
        raise SystemExit(f"Incomplete GPU benchmark. See {log}")
    if enhanced and "bloom=1" not in text:
        raise SystemExit(f"Enhanced bloom graph missing. See {log}")
    for blocks, name in (("14", "Default"), ("23", "Enhanced" if enhanced else "Color balance + vignette")):
        samples = [list(map(float, row[1:])) for row in rows if row[0] in blocks]
        frames, gpu, hdr, display = zip(*samples)
        if blocks == "14" and (max(hdr) or max(display)):
            raise SystemExit(f"Unexpected shader pass on Default. See {log}")
        print(name, len(samples), "frames, median ms", round(statistics.median(frames), 3),
              "p95 ms", round(statistics.quantiles(frames, n=100)[94], 3),
              "GPU ms", round(statistics.median(gpu), 3),
              "GPU p95 ms", round(statistics.quantiles(gpu, n=100)[94], 3),
              "GPU mean ms", round(statistics.mean(gpu), 3))
        if not enhanced:
            print("Median HDR/display pass ms", round(statistics.median(hdr), 3),
                  round(statistics.median(display), 3))


HEADER = """version: 1
name: Live edit test
stage: display
divisor: 2
---
"""


def run(args, folder, oblivion):
    binary = args.numidium.resolve()
    profile = folder / ("oblivion" if oblivion else "morrowind")
    profile.mkdir()
    if oblivion:
        prepare_prison(binary, args.oblivion.resolve(), profile, skip_menu=True)
        finish_creation(profile)
    else:
        prepare_snapshot(args, profile)
        if args.animated_water:
            settings = profile / "settings.cfg"
            config = settings.read_text(encoding="utf8")
            # Strip only the shader setting inside the copied Water section.
            config = re.sub(r"(?ms)(^\[Water\][^[]*?)^shader *= *true *$", r"\g<1>shader = false", config)
            settings.write_text(config, encoding="utf8")
    scripts = profile / "resources/vfs/scripts/numidium-v2"
    startup = scripts / "startup.v2.lua"
    if oblivion:
        shutil.copyfile(binary.parent / "resources/vfs/scripts/numidium-v2/startup.v2.lua", startup)
    else:
        loader = CLIENT.split("        elseif frame >= 4 then")[0]
        loader = loader.replace("SNAPSHOT", json.dumps(args.snapshot, ensure_ascii=False))
        if args.spotlights:
            loader = loader.replace("if frame == 2 then", "if frame == 2 or frame == 485 then")
        if args.mist:
            loader += """        elseif frame >= 4 then
            services.CameraService.CurrentCamera.Pitch = -0.06
"""
        startup.write_text(loader + "        end\n    end)\nend)\n", encoding="utf8")
    if args.spotlights:
        (profile / "data/midnight.nscripts").write_text("SERVER: midnight.v2.lua\n", encoding="utf8")
        (profile / "data/midnight.v2.lua").write_text(MIDNIGHT, encoding="utf8")
        with (profile / "numidium.cfg").open("a", encoding="utf8") as output:
            output.write("\ncontent=midnight.nscripts\n")
    if args.spotlights or oblivion or args.bounce:
        settings = profile / "settings.cfg"
        config = settings.read_text(encoding="utf8")
        if args.bounce:
            config = re.sub(r"(?m)^framerate limit *=.*$", "framerate limit = 0", config)
        if "[Shadows]" not in config:
            config += "\n[Shadows]\n"
        config = re.sub(r"(?m)^(?:enable|object) shadows *=.*$", "", config)
        settings.write_text(config.replace("[Shadows]", "[Shadows]\nenable shadows = true\nobject shadows = true", 1),
                            encoding="utf8")
    entry = scripts / "shaders.v2.lua"
    source = entry.read_text(encoding="utf8")
    assert source.count("Shaders.new(Game)") == 1
    effects = profile / "data/shaders/effects"
    effects.mkdir(parents=True)
    fixture = effects / "fixture.nfx"
    fixture.write_text(HEADER + "return color;\n", encoding="utf8")
    (effects / "other.nfx").write_text("game: unsupported\n" + HEADER + "return color;\n", encoding="utf8")
    env = dict(os.environ, NUMIDIUM_DEBUG_LEVEL="VERBOSE", TEMP=str(profile), TMP=str(profile),
               NUMIDIUM_VSG_CAPTURE_WORLD_ONLY="1", NUMIDIUM_VSG_CAPTURE_FRAMES="85,165")
    command = [binary, "--replace=config", "--config", profile]
    if oblivion:
        command.append("--skip-menu")
    if args.benchmark:
        return benchmark(command, profile, env, entry, source, args.enhanced)
    isolate = args.lanterns or args.transparency or args.water_edge or args.mist or args.volumes
    if args.bounce or args.capture or args.stability or args.materials or args.spotlights or isolate:
        driver = STABILITY if args.stability else CAPTURE
        if args.materials:
            add_material_fixture(profile)
            driver = MATERIALS
        if isolate:
            if args.volumes:
                first, second = "LocalScattering", "VolumeShadows"
            elif args.mist:
                first, second = "GroundMist", "RiverMist"
            elif args.water_edge:
                first, second = "ReflectionBlur", "WaveStrength"
            elif args.transparency:
                first, second = "ReflectionProbe", "Reflections"
            else:
                first, second = "IndirectLight", "ContactShadows"
            driver = ISOLATE.replace("FIRST_SETTING", first).replace("SECOND_SETTING", second)
            driver = driver.replace("CHECK_MIST", str(args.mist).lower())
        if args.spotlights:
            driver = SPOTLIGHTS
            with (scripts / "world_ui.v2.lua").open("a", encoding="utf8") as output:
                output.write(PAUSE_WORLD.replace("frames == 45", "frames == 130"))
        if args.bounce or args.stability or args.materials or isolate:
            with (scripts / "world_ui.v2.lua").open("a", encoding="utf8") as output:
                output.write(PAUSE_WORLD)
        if args.bounce:
            driver = BOUNCE
            env["NUMIDIUM_VSG_CAPTURE_FRAMES"] = "85,185,285,385,485"
        elif args.spotlights:
            env["NUMIDIUM_VSG_CAPTURE_FRAMES"] = "195,325,440,665,785,895"
        elif args.stability:
            env["NUMIDIUM_VSG_CAPTURE_FRAMES"] = ",".join(map(str, STABILITY_FRAMES))
        else:
            env["NUMIDIUM_VSG_CAPTURE_FRAMES"] = "85,205,305,395" if args.mist else "85,205,305"
        entry.write_text(source.replace("Shaders.new(Game)", driver), encoding="utf8")
        log = profile / "capture.log"
        with log.open("w", encoding="utf8") as stream:
            subprocess.run(command, cwd=profile, env=env, stdout=stream, stderr=subprocess.STDOUT, timeout=120, check=True)
        text = log.read_text(encoding="utf8", errors="replace")
        if " E] " in text or "NFX_CAPTURED" not in text or (not args.bounce and "bloom=1" not in text):
            raise SystemExit(f"Capture failed. See {log}")
        if args.bounce:
            return check_bounce(profile, text)
        # The indoor transparency comparison fixes exposure and has no sun glare to meter.
        if not (args.transparency or args.volumes) and "meter=1" not in text:
            raise SystemExit(f"Enhanced exposure pass missing. See {log}")
        graphs = re.findall(r"VSG effects: .*?cloudSize=(\d+) volumeQuality=(\d+) meter=(\d+)", text)
        surface = re.findall(r"traceQuality=(\d+) probe=(\d+) rain=(\d+)", text)
        if not any(int(q) and int(p) for q, p, _ in surface):
            raise SystemExit(f"Enhanced indirect illumination missing. See {log}")
        if not args.stability and surface[-1] != ("0", "0", "0"):
            raise SystemExit(f"Default did not release material passes. See {log}")
        if oblivion and any(int(rain) for _, _, rain in surface):
            raise SystemExit(f"Rain passes active indoors. See {log}")
        default_graph = ("0", "1", "1") if oblivion else ("0", "0", "0")
        if not args.stability and (not graphs or graphs[-1] != default_graph):
            raise SystemExit(f"Default did not release atmospheric passes. See {log}")
        if "scatter=1" not in text or not any(int(q) for _, q, _ in graphs):
            raise SystemExit(f"Missing local light volume. See {log}")
        if oblivion and ("sunVolume=1" in text or any(size != "0" for size, _, _ in graphs)):
            raise SystemExit(f"Outdoor atmospheric passes in the prison. See {log}")
        if "VSG atmosphere: clouds=textures" in text and not any(
                int(size) and int(quality) and int(meter) for size, quality, meter in graphs):
            raise SystemExit(f"Enhanced sky or lighting volume missing. See {log}")
        if args.spotlights:
            return check_spotlights(profile, text)
        if args.stability:
            setup, captured, _ = text.partition(f"VSG captured UI frame {STABILITY_FRAMES.start}")
            if not captured or "NFX_PAUSED" not in setup or "accumulate=1" not in setup:
                raise SystemExit(f"Missing paused scene or temporal AA. See {log}")
            return check_stability(profile)
        if isolate:
            if "NFX_PAUSED" not in text.partition("VSG captured UI frame 85")[0]:
                raise SystemExit(f"Scene did not pause before the first capture. See {log}")
            if args.volumes:
                return check_volumes(profile)
            if args.water_edge:
                return check_water_edge(profile)
            if args.mist:
                return check_mist(profile)
            return check_transparency(profile) if args.transparency else check_lanterns(profile)
        if args.animated_water and not oblivion:
            reflections = re.findall(r"VSG effects: water=1 reflection=(\d+)", text)
            if ("VSG animated surface:" not in text or not reflections or reflections[0] != "0"
                    or reflections[-1] != "0" or not any(int(n) for n in reflections)):
                raise SystemExit(f"Water material did not switch and restore. See {log}")
        # Report drift separately because actors, weather and water animate.
        captures = []
        for n in (85, 205, 305):
            width, height, rgb = read_frame(next(profile.rglob(f"vsg-ui-{n}.bmp")))
            captures.append(b"".join(rgb(x, y) for x in range(0, width, 8) for y in range(0, height, 8)))
        if args.materials:
            if ("2", "1", "1") not in surface or "NFX_PAUSED" not in text:
                raise SystemExit(f"Missing wet material pass or pause. See {log}")
            for name, a, b in zip(("parallax", "rain"), captures, captures[1:]):
                delta = statistics.mean(abs(x - y) for x, y in zip(a, b, strict=True))
                print(name, "mean absolute channel change", round(delta, 3))
                if delta < 0.15:
                    raise SystemExit(f"No visible {name} response. Use a nearby Balmora street view. See {log}")
            return
        for name, frame in zip(("Enhanced", "restored"), captures[1:]):
            delta = statistics.mean(abs(a - b) for a, b in zip(captures[0], frame, strict=True))
            print(profile.name, name, "mean absolute channel change", round(delta, 3))
        return
    for restart in range(3):
        if restart:
            env.pop("NUMIDIUM_VSG_CAPTURE_FRAMES", None)
        driver = DRIVER.replace("RESTART", str(restart))
        entry.write_text(source.replace("Shaders.new(Game)", driver), encoding="utf8")
        log = profile / (f"restart{restart}.log" if restart else "client.log")
        with log.open("w", encoding="utf8") as stream:
            proc = subprocess.Popen(command, cwd=profile, env=env, stdout=stream, stderr=subprocess.STDOUT)
            deadline = time.monotonic() + 100
            edited = repaired = False
            try:
                while proc.poll() is None and time.monotonic() < deadline:
                    time.sleep(.15)
                    text = log.read_text(encoding="utf8", errors="replace")
                    if not edited and "NFX_EDIT" in text:
                        fixture.write_text(HEADER + "return invalidName;\n", encoding="utf8")
                        edited = True
                    if not repaired and "NFX_REJECTED" in text:
                        fixture.write_text(HEADER + "return color * 0.95;\n", encoding="utf8")
                        repaired = True
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
        text = log.read_text(encoding="utf8", errors="replace")
        required = [
            ["NFX_PASSED", "VSG NFX passes: 3", "NFX_REJECTED", "bloom=1 accumulate=1 detailFilter=1"],
            ["NFX_SAVED"],
            ["NFX_RESTORED"],
        ][restart]
        if oblivion and restart == 0:
            required += ["VSG spotlight fixtures: 4", "spotShadows=2"]
        if proc.returncode or " E] " in text or not all(marker in text for marker in required):
            raise SystemExit(f"Shader test failed. See {log}")
        for line in text.splitlines():
            if "NFX_TIMINGS" in line:
                print(line)
        print(profile.name, ["shader checks passed", "Enhanced saved", "default restored"][restart], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--benchmark", action="store_true", help="Time Default and both sample passes in ABBA order")
    parser.add_argument("--enhanced", action="store_true", help="Benchmark Enhanced instead of sample effects")
    mode.add_argument("--stability", action="store_true", help="Check paused Enhanced frames for temporal shimmer")
    mode.add_argument("--transparency", action="store_true",
                      help="Check reflections with --snapshot InteriorLeaves or InteriorTapestry")
    mode.add_argument("--spotlights", action="store_true", help="Check Balmora lanterns at midnight in FPSTest")
    mode.add_argument("--lanterns", action="store_true", help="Check bounce and contact shadows in the Lanterns save")
    mode.add_argument("--bounce", action="store_true", help="Isolate world-space transport in the prison or a Morrowind exterior")
    mode.add_argument("--volumes", action="store_true", help="Isolate local light shafts in Lanterns or the Imperial Prison")
    mode.add_argument("--mist", action="store_true", help="Check river haze and displaced silhouettes in WaterEdge")
    mode.add_argument("--water-edge", action="store_true", help="Check planar reflections in the WaterEdge save")
    mode.add_argument("--materials", action="store_true", help="Check parallax and rain in a Balmora street save")
    mode.add_argument("--capture", action="store_true", help="Capture Default, Enhanced and restored Default")
    parser.add_argument("--animated-water", action="store_true",
                        help="Start with simple water to verify Enhanced reflections and Default restoration")
    parser.add_argument("--profile", type=Path)
    parser.add_argument("--world", type=uuid.UUID)
    parser.add_argument("--snapshot", help="Save name (defaults to FPSTest, Lanterns or WaterEdge depending on mode)")
    parser.add_argument("--oblivion", type=Path, help="Oblivion Data directory")
    options = parser.parse_args()
    if options.spotlights and options.oblivion:
        parser.error("--spotlights requires a Morrowind FPSTest snapshot only")
    if options.transparency and (options.oblivion or not options.snapshot):
        parser.error("--transparency requires a Morrowind --snapshot of leaves or tapestry")
    if options.water_edge or options.mist:
        if options.oblivion:
            parser.error("WaterEdge checks require a Morrowind snapshot only")
        if options.snapshot is None:
            options.snapshot = "WaterEdge"
    if options.snapshot is None:
        options.snapshot = "Lanterns" if options.lanterns or options.volumes else "FPSTest"
    if bool(options.profile) != bool(options.world) or not (options.world or options.oblivion):
        parser.error("Supply --profile and --world or --oblivion")
    if options.lanterns and options.oblivion:
        parser.error("--lanterns requires a Morrowind snapshot only")
    if options.materials and options.oblivion:
        parser.error("--materials requires a Morrowind snapshot only")
    root = Path(__file__).resolve().parents[1] / "ai-tests"
    root.mkdir(exist_ok=True)
    result = Path(tempfile.mkdtemp(prefix="shaders-", dir=root))
    print(result, flush=True)
    if options.world:
        run(options, result, False)
    if options.oblivion:
        run(options, result, True)
