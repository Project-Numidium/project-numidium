local WeatherLighting = require('scripts.numidium-v2.morrowind.weather_lighting')
local Services = Numidium.Services
local WeatherService = Services.WeatherService
local Vector3 = Numidium.Vector3
local RenderService = Services.RenderService
local redMountain = Vector3.new(25000, 70000, 0)

local WeatherController = {}
WeatherController.__index = WeatherController

function WeatherController.new()
    return setmetatable({Brightness = {}}, WeatherController)
end

local function Direction(profile, wind)
    if profile.FromRedMountain then
        local actor = Services.PlayerService.LocalPlayer.Actor
        local position = actor.Position
        local offset = Vector3.new(position.X, position.Y, 0) - redMountain

        if offset.Magnitude > 0 then
            return offset.Unit
        end
    end

    return wind
end

function WeatherController:Thunder(profile, weight, delta)
    if not profile or profile.ThunderFrequency <= 0 then
        return 0
    end

    local threshold = profile.ThunderThreshold

    if weight <= threshold then
        self.Brightness[profile] = nil
        return 0
    end

    local flash = math.max(0, (self.Brightness[profile] or 0) - profile.FlashDecrement * delta)
    local strength = (weight - threshold) / (1 - threshold)
    local chance = profile.ThunderFrequency * (10 / 60) * delta * strength

    if chance > 0 and math.random() < chance then
        local distance = math.random(4)
        local sound = profile.ThunderSounds[distance]

        flash += 1 - (distance - 1) * 0.25

        if sound and sound ~= '' then
            Services.SoundService.playSound(sound)
        end
    end

    self.Brightness[profile] = flash
    return flash
end

function WeatherController:Present(progress, delta)
    local state = self.State
    local current = state.Current
    local target = state.Next
    local direction = Direction(current, state.WindDirection)
    local nextDirection = if target then Direction(target, state.WindDirection) else direction
    local threshold = if target then target.RainThreshold else 0.5

    if threshold <= 0 or threshold >= 1 then
        threshold = 0.5
    end

    -- Lighting blends continuously. Fade the old precipitation and sound loops out
    -- before switching profiles, then fade the new ones in.
    local useNext = progress >= threshold
    local intensity = if useNext then (progress - threshold) / (1 - threshold) else 1 - progress / threshold
    local clouds = if target then math.min(1, progress / target.CloudBlendLimit) else 0

    WeatherLighting.Apply(state, progress)
    RenderService:PresentWeather({
        Current = current.RecordId,
        Next = if target then target.RecordId else nil,
        Blend = progress,
        Wind = direction,
        NextWind = nextDirection,
        UseNextEffects = useNext,
        Intensity = intensity,
        CloudBlend = clouds,
        Flash = self:Thunder(current, 1 - progress, delta) + self:Thunder(target, progress, delta),
    })
end

function WeatherController:OnWeatherChanged(state)
    self.State = state
    table.clear(self.Brightness)

    if not state then
        WeatherLighting.Apply(nil, 0)
        -- Ordinary interiors have no regional sky. Keep a neutral profile for indoor lighting.
        RenderService:PresentWeather({
            Current = 'Clear',
            Blend = 0,
            Wind = Vector3.new(0, 1, 0),
            NextWind = Vector3.new(0, 1, 0),
            UseNextEffects = false,
            Intensity = 0,
            CloudBlend = 0,
            Flash = 0,
        })
        return
    end

    self.LightingElapsed = 0
    self.Seconds = Services.TimeService:GetTime().SimulationSeconds
    self:Present(state.TransitionProgress, 0)
end

function WeatherController:Update(delta)
    local state = self.State

    if not state then
        return
    end

    if Services.UIService:IsPaused() then
        delta = 0
    end

    if not state.Next then
        if state.Current.FromRedMountain or state.Current.ThunderFrequency > 0 then
            self:Present(0, delta)
        else
            self.LightingElapsed += delta

            if self.LightingElapsed >= 0.25 then
                self.LightingElapsed = 0
                WeatherLighting.Apply(state, 0)
            end
        end

        return
    end

    -- Interpolate within a single clock publication. A paused or disconnected
    -- world cannot continue forecasting on the client's wall clock.
    local sample = Services.TimeService:GetTime().SimulationSeconds

    self.Seconds = math.clamp(self.Seconds + delta, sample, sample + 0.25)
    self:Present(math.clamp((self.Seconds - state.TransitionStart) / state.TransitionDuration, 0, 1), delta)
end

function WeatherController:Mount()
    self:OnWeatherChanged(WeatherService:GetLocalWeather())

    WeatherService.WeatherChanged:Connect(function(state)
        self:OnWeatherChanged(state)
    end)

    Services.RunService.PreRender:Connect(function(delta)
        self:Update(delta)
    end)
end

return WeatherController
