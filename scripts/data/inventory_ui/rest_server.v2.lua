local services = Numidium.Services
local time = services.TimeService
local initialized = false
local passed = 0

time:SetTimeScale(0)
services.RunService.Heartbeat:Connect(function()
    local player = services.PlayerService:GetPlayers()[1]
    local actor = player and player.Actor

    if not initialized and actor and actor.IsGrounded then
        initialized = true
        if actor:GetAttribute('RestEnabled') then
            actor.Morrowind.Stats.Health.Current = 10
        end

        local class = Numidium.Morrowind.Records.Classes:Get(actor.Morrowind.ClassId)
        local skill = actor.Morrowind.Stats.Skills[class.MajorSkills[1]]
        assert(skill:AddExperience(11))
        assert(actor.Morrowind.Stats.CanLevelUp)
        actor:SetAttribute('ReadyForTest', true, true)
    end
end)

time.TimePassed:Connect(function(source, hours)
    assert(hours == 1 and (source == 'Rest' or source == 'Wait'))
    passed += hours
    local actor = services.PlayerService:GetPlayers()[1].Actor
    actor:SetAttribute('HoursPassed', passed, true)
end)
