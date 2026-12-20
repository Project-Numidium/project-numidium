-- SERVER. Store one forecast per region on the world clock. Cells are projections for
-- replication and movement prediction, never independent weather generators.
local WeatherService, RegionWeather, native, RegionId, Snapshot, Notify = ...
local PlayerService = native.PlayerService
local WorldService = native.WorldService
local Weathers = native.Weathers
local Regions = native.Records.Regions
local hours = native.Hours
local clock = native.Clock
local profiles = Weathers:GetAll()
local interval = (if hours > 0 then hours else 20) * 3600
local seconds = clock:GetAttribute('Seconds') or 0
local elapsed = clock:GetAttribute('Elapsed') or 0
local forecasts = {}
local projections = setmetatable({}, {__mode = 'k'})

local function ReadState(id, data)
    return Snapshot(id, data.Current, data.Next, data.Start, data.Duration, data.Angle, data.Deadline)
end

local function Publish(cell, data)
    if projections[cell] == data.Revision then
        return
    end

    local weather = profiles[data.Current + 1]

    cell:SetAttribute('Weather', data.Current, true)
    cell:SetAttribute('NextWeather', data.Next, true)
    cell:SetAttribute('WeatherStart', data.Start, true)
    cell:SetAttribute('WeatherDuration', data.Duration, true)
    cell:SetAttribute('WeatherDeadline', data.Deadline, true)
    cell:SetAttribute('WindAngle', data.Angle, true)
    cell:SetAttribute('Storm', weather.IsStorm, true)
    cell:SetAttribute('WindOriginX', if weather.FromRedMountain then 25000 else nil, true)
    cell:SetAttribute('WindOriginY', if weather.FromRedMountain then 70000 else nil, true)
    cell:SetAttribute('WeatherRevision', data.Revision, true)
    if cell:GetAttribute('WeatherPeriod') then
        cell:SetAttribute('WeatherPeriod', nil)

        for _, profile in profiles do
            cell:SetAttribute('Chance' .. profile.ScriptId, nil)
        end
    end

    projections[cell] = data.Revision
end

local function Commit(id, data)
    data.Revision = (data.Revision or 0) + 1
    native.Save(clock, 'Weather/' .. id, data, true)

    for _, cell in WorldService:GetCells() do
        local region = cell:GetAttribute('Region')

        if region and RegionId(region) == id then
            Publish(cell, data)
        end
    end

    Notify(ReadState(id, data))
end

local function Roll(data)
    local roll = math.random(100)

    for _, weather in profiles do
        roll -= data[weather.RecordId] or 0

        if roll <= 0 then
            return weather.ScriptId
        end
    end

    return 0
end

local function SetCurrent(data, index)
    data.Current = index
    data.Next = nil
    data.Start = nil
    data.Duration = nil
    data.Queued = nil
    data.QueuedDuration = nil
end

local function Transition(data, index, duration)
    if data.Next then
        data.Queued = if data.Next ~= index then index else nil
        data.QueuedDuration = if data.Queued then duration else nil
    elseif data.Current ~= index then
        data.Next = index
        data.Start = seconds
        data.Duration = duration
    end
end

local function LoadChances(data, record, cell)
    if record then
        for _, entry in record.WeatherChances do
            local profile = Weathers:Get(entry.WeatherId)

            if profile then
                data[profile.RecordId] = entry.Chance
            end
        end
    elseif cell then
        for _, profile in profiles do
            data[profile.RecordId] = cell:GetAttribute('Chance' .. profile.ScriptId) or 0
        end
    end
end

local function FindSavedCell(id, fallback)
    -- Older saves could have several different forecasts for the same region.
    for _, player in PlayerService:GetPlayers() do
        local cell = player.Actor and player.Actor.Parent

        if cell and RegionId(cell:GetAttribute('Region') or '') == id and cell:GetAttribute('Weather') then
            return cell
        end
    end

    for _, cell in WorldService:GetCells() do
        if RegionId(cell:GetAttribute('Region') or '') == id and cell:GetAttribute('Weather') then
            return cell
        end

        if not fallback and RegionId(cell:GetAttribute('Region') or '') == id then
            fallback = cell
        end
    end

    return fallback
end

local function Advance(id, data, skipped)
    local dirty = false

    while data.Next and (skipped or seconds >= data.Start + data.Duration) do
        local finish = data.Start + data.Duration
        local queued = data.Queued
        local duration = data.QueuedDuration

        SetCurrent(data, data.Next)

        if queued then
            Transition(data, queued, duration)
            data.Start = finish
        end

        dirty = true
    end

    if elapsed >= data.Deadline then
        local index = Roll(data)
        local missed = math.floor((elapsed - data.Deadline) / interval)

        data.Angle = math.random() * 2 * math.pi
        data.Deadline += (missed + 1) * interval

        if skipped or missed > 0 then
            SetCurrent(data, index)
        else
            Transition(data, index, profiles[index + 1].TransitionSeconds)
        end

        dirty = true
    end

    if dirty then
        Commit(id, data)
    end
end

local function GetForecast(id, cell)
    if forecasts[id] then
        return forecasts[id]
    end

    local data = native.Load(clock, 'Weather/' .. id)

    if data.Current then
        forecasts[id] = data
        Advance(id, data, false)
        return data
    end

    local record = Regions:Get(id)
    cell = FindSavedCell(id, cell)

    if not cell and not record then
        return nil
    end

    LoadChances(data, record, cell)

    local override = 'Weather:' .. id
    local pending = clock:GetAttribute(override)
    local saved = pending or (cell and cell:GetAttribute('Weather'))

    if pending then
        clock:SetAttribute(override, nil)
    end

    data.Current = if saved and profiles[saved + 1] then saved else Roll(data)
    data.Angle = (cell and cell:GetAttribute('WindAngle')) or math.random() * 2 * math.pi
    -- The old per-cell scheduler used fixed six-hour boundaries.
    local period = cell and cell:GetAttribute('WeatherPeriod')
    local boundary = if period then (period + 1) * 6 * 3600 else 0

    data.Deadline = if boundary > elapsed then boundary else elapsed + interval
    forecasts[id] = data

    Commit(id, data)
    return data
end

function WeatherService:GetRegionWeather(region)
    local id = RegionId(region)
    local data = GetForecast(id)

    return if data then ReadState(id, data) else nil
end

local function CheckProfile(profile)
    assert(type(profile) == 'table' and Weathers:Get(profile.RecordId) == profile, 'Expected a weather record')
    return profile.ScriptId
end

function RegionWeather:SetWeather(profile)
    local data = forecasts[self.RegionId]

    local index = CheckProfile(profile)

    if data.Current == index and not data.Next then
        return
    end

    SetCurrent(data, index)
    Commit(self.RegionId, data)
end

function RegionWeather:TransitionTo(profile, duration)
    local index = CheckProfile(profile)
    local data = forecasts[self.RegionId]

    duration = duration or profile.TransitionSeconds
    assert(type(duration) == 'number' and duration > 0 and duration < math.huge, 'Invalid transition duration')

    if (data.Queued or data.Next or data.Current) == index then
        return
    end

    Transition(data, index, duration)
    Commit(self.RegionId, data)
end

function RegionWeather:GetChances()
    local data = forecasts[self.RegionId]
    local chances = {}

    for _, profile in profiles do
        chances[profile.RecordId] = data[profile.RecordId] or 0
    end

    return table.freeze(chances)
end

function RegionWeather:SetChances(chances)
    local data = forecasts[self.RegionId]
    local values = {}

    for id, chance in chances do
        local weather = assert(Weathers:Get(id), 'Unknown weather')

        assert(type(chance) == 'number' and chance >= 0 and chance <= 100, 'Invalid weather chance')
        values[weather.RecordId] = chance
    end

    for _, profile in profiles do
        data[profile.RecordId] = values[profile.RecordId] or 0
    end

    local target = profiles[(data.Queued or data.Next or data.Current) + 1]

    if data[target.RecordId] == 0 then
        local index = Roll(data)
        Transition(data, index, profiles[index + 1].TransitionSeconds)
    end

    Commit(self.RegionId, data)
end

local function UpdateCell(cell)
    if projections[cell] then
        return
    end

    local region = cell:GetAttribute('Region')

    if region then
        local id = RegionId(region)
        local data = GetForecast(id, cell)

        Publish(cell, data)
    end
end

local function OnPlayerAdded(player)
    local cell = player.Actor and player.Actor.Parent

    if cell then
        UpdateCell(cell)
    end
end

PlayerService.PlayerAdded:Connect(OnPlayerAdded)

table.freeze(RegionWeather)

return function(now, gameTime)
    local skipped = gameTime - elapsed > (now - seconds) * (clock:GetAttribute('TimeScale') or 30) + 1

    seconds = now
    elapsed = gameTime

    for id, data in forecasts do
        Advance(id, data, skipped)
    end

    return UpdateCell
end
