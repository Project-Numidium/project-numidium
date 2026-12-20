local WeatherService, native = ...
local PlayerService = native.PlayerService
local WorldService = native.WorldService
local Weathers = native.Weathers
local Vector3 = native.Vector3
local Signal = native.Signal
local clock = native.Clock
local profiles = Weathers:GetAll()
local changed = Signal.new()
local RegionWeather = {}
RegionWeather.__index = RegionWeather

WeatherService.WeatherChanged = changed.Event

function WeatherService:GetProfiles()
    return profiles
end

local function RegionId(region)
    local id = if type(region) == 'string' then region else region.RecordId

    return string.lower(id)
end

local function Snapshot(region, current, target, start, duration, angle, deadline)
    local seconds = clock:GetAttribute('Seconds') or 0
    local progress = if target then math.clamp((seconds - start) / duration, 0, 1) else 0

    return table.freeze(setmetatable({
        RegionId = region,
        Current = profiles[current + 1],
        Next = if target then profiles[target + 1] else nil,
        TransitionStart = start,
        TransitionDuration = duration,
        TransitionProgress = progress,
        WindDirection = Vector3.new(math.sin(angle), math.cos(angle), 0),
        NextChange = deadline,
    }, RegionWeather))
end

local function Notify(state)
    -- A mod listener must not interrupt a simulation step or another region's update.
    local ok, message = pcall(changed.Fire, changed, state)

    if not ok then
        print('WeatherChanged callback failed', message)
    end
end

if native.StartRegions then
    return native.StartRegions(WeatherService, RegionWeather, native, RegionId, Snapshot, Notify)
end

table.freeze(RegionWeather)

-- A client only has the forecasts for regions in its replication area.
local function ReadCell(cell)
    local region = cell:GetAttribute('Region')
    local current = cell:GetAttribute('Weather')

    if not region or not current or not profiles[current + 1] then
        return nil
    end

    return Snapshot(RegionId(region), current, cell:GetAttribute('NextWeather'), cell:GetAttribute('WeatherStart'),
        cell:GetAttribute('WeatherDuration'), cell:GetAttribute('WindAngle') or 0, cell:GetAttribute('WeatherDeadline'))
end

local player = PlayerService.LocalPlayer

function WeatherService:GetLocalWeather()
    local actor = player and player.Actor
    local cell = actor and actor.Parent

    return if cell then ReadCell(cell) else nil
end

function WeatherService:GetRegionWeather(region)
    local id = RegionId(region)

    for _, cell in WorldService:GetCells() do
        if string.lower(cell:GetAttribute('Region') or '') == id then
            local state = ReadCell(cell)

            if state then
                return state
            end
        end
    end

    return nil
end

local connection
local function WatchCell()
    if connection then
        connection:Disconnect()
        connection = nil
    end

    local cell = player.Actor and player.Actor.Parent

    if cell then
        connection = cell:GetAttributeChangedSignal('WeatherRevision'):Connect(function()
            Notify(ReadCell(cell))
        end)
    end

    Notify(WeatherService:GetLocalWeather())
end

if player and player.Actor then
    player.Actor:GetPropertyChangedSignal('Parent'):Connect(WatchCell)
    WatchCell()
end
