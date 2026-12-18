local TimeService, isPrivate = ...

local function OnTimePassageRequested(source)
    return isPrivate
end

local function OnRestRequested(source)
    return isPrivate
end

TimeService.OnTimePassageRequested:Connect(OnTimePassageRequested)
TimeService.OnRestRequested:Connect(OnRestRequested)
