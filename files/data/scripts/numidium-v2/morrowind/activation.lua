local doorSwingSeconds = 1

local function ChooseDoorAction(door)
    if door:GetAttribute('Locked') then
        return 'Reject', 'Locked'
    end

    if door:GetAttribute('Trapped') then
        return 'Reject'
    end

    if door:GetAttribute('Teleport') then
        return 'Standard', 'Travel'
    end

    return 'Standard', if door.IsOpen then 'Close' else 'Open'
end

local function Decide(request)
    if request.TargetType == 'Door' then
        if request.Target then
            return ChooseDoorAction(request.Target)
        end

        return 'Standard'
    end

    if request.TargetType == 'NPC' or request.TargetType == 'Creature' then
        return 'Standard', 'Interact'
    end

    return 'Reject'
end

return Decide, doorSwingSeconds
