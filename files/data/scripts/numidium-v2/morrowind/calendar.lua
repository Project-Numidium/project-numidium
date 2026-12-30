local TimeService, clock, isServer, ApproveTime, NotifyTime, RenderSeconds = ...
local monthLengths = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}

local function Calendar(hours, seconds)
    local days = math.floor(hours / 24)
    local date = 227 + days
    local month = 1
    local day = date % 365

    while day >= monthLengths[month] do
        day -= monthLengths[month]
        month += 1
    end

    return {
        Year = 427 + math.floor(date / 365),
        Month = month,
        Day = day + 1,
        Hour = hours % 24,
        DaysPassed = days + 1,
        TimeScale = clock:GetAttribute('TimeScale') or 30,
        SimulationSeconds = seconds,
    }
end

local function GetTime()
    local elapsed = clock:GetAttribute('Elapsed') or 0
    return Calendar(9 + elapsed / 3600, clock:GetAttribute('Seconds') or 0)
end

TimeService.GetTime = GetTime

if not isServer then
    function TimeService:GetRenderTime()
        local gameSeconds, simulationSeconds = RenderSeconds()

        if not gameSeconds then
            return GetTime()
        end

        -- The renderer counts whole days using the one-based DaysPassed field.
        return Calendar(gameSeconds / 3600 - 24, simulationSeconds)
    end

    return
end

local pending = {}
local seconds = clock:GetAttribute('Seconds') or 0
local elapsed = clock:GetAttribute('Elapsed') or 0

-- Clients need the effective rate even when no script overrides Morrowind's default.
clock:SetAttribute('TimeScale', GetTime().TimeScale, true)

local function PublishTime()
    clock:SetAttribute('Elapsed', elapsed, true)
    clock:SetAttribute('Seconds', seconds, true)

    local date = GetTime()

    for _, field in {'Year', 'Month', 'Day', 'Hour', 'DaysPassed'} do
        clock:SetAttribute(field, date[field], true)
    end
end

local passingTime = false

-- Authorize one request before taking a snapshot. Rest applies it in interruptible
-- hourly steps, while other callers apply their full duration immediately.
local function BeginTimePassage(source)
    if passingTime then
        return nil
    end

    passingTime = true
    local approved = ApproveTime(source)
    passingTime = false

    if not approved then
        return nil
    end

    return function(hours)
        passingTime = true
        elapsed += hours * 3600

        PublishTime()
        NotifyTime(source, hours)
        passingTime = false
    end
end

function TimeService:PassTime(source, hours)
    assert(type(hours) == 'number' and hours > 0 and hours <= 24 * 365)
    local advance = BeginTimePassage(source)

    if not advance then
        return false
    end

    advance(hours)
    return true
end

function TimeService:SetTimeScale(scale)
    assert(type(scale) == 'number' and scale >= 0 and scale <= 10000, 'Invalid time scale')
    clock:SetAttribute('TimeScale', scale, true)

    if clock:GetAttribute('Seconds') then
        PublishTime()
    end
end

function TimeService:SetPauseWhenEmpty(pause)
    assert(type(pause) == 'boolean', 'Expected a boolean')
    clock:SetAttribute('PauseWhenEmpty', pause, true)
end

function TimeService:Delay(delay, callback)
    assert(type(delay) == 'number' and delay >= 0 and delay < math.huge, 'Invalid delay')
    assert(type(callback) == 'function' and #pending < 256, 'Invalid or excessive timers')

    local timer = {Due = seconds + delay, Callback = callback}
    table.insert(pending, timer)

    return function()
        timer.Callback = nil
    end
end

local function Advance(delta, occupied)
    if not occupied and clock:GetAttribute('PauseWhenEmpty') ~= false then
        return nil
    end

    local previous = seconds
    seconds += delta
    elapsed += delta * (clock:GetAttribute('TimeScale') or 30)

    if math.floor(seconds * 4) ~= math.floor(previous * 4) then
        PublishTime()
    end

    for index = #pending, 1, -1 do
        local timer = pending[index]

        if not timer.Callback or timer.Due <= seconds then
            table.remove(pending, index)

            if timer.Callback then
                local ok, message = pcall(timer.Callback)

                if not ok then
                    print('Scheduled callback failed', message)
                end
            end
        end
    end

    return seconds, elapsed
end

return Advance, BeginTimePassage
