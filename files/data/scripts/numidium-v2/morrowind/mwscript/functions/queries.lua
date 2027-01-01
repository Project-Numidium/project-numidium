local function GetDistance(context, id)
    local source = context:ResolveReference()
    local other = context:ResolveReference(id)
    if not source or not other then
        return 0
    end
    if source.SpaceId ~= other.SpaceId then
        return 3.4028234663852886e38
    end
    return (source.Position - other.Position).Magnitude
end

return function(service)
    service:RegisterFunction('GetDistance', GetDistance)

    service:RegisterFunction('GetPos', function(context, axis)
        local source = context:ResolveReference()
        return if source then source.Position[string.upper(axis)] else 0
    end)

    service:RegisterFunction('GetDisabled', function(context)
        local source = context:ResolveReference()
        return not source or source.Disabled
    end)

    service:RegisterFunction('GetSecondsPassed', function(context)
        return context.DeltaTime
    end)

    service:RegisterFunction('GetAIPackageDone', function(context)
        return context.Target:GetAttribute('Package') == 'Idle'
    end)

    service:RegisterFunction('MenuMode', function(context)
        return context.MenuMode
    end)

    service:RegisterFunction('SayDone', function(context)
        return not context.IsSpeaking
    end)

    service:RegisterFunction('GetButtonPressed', function(context)
        return context:GetButtonPressed()
    end)

    service:RegisterFunction('OnActivate', function(context)
        return context.OnActivate
    end)

    service:RegisterFunction('Random', function(context, limit)
        return if limit > 0 then math.random(0, limit - 1) else 0
    end)

    service:RegisterFunction('ScriptRunning', function(context, name)
        return context:IsRunning(name)
    end)

    service:RegisterFunction('GetItemCount', function(context, id)
        return context:GetItemCount(id)
    end)

    service:RegisterFunction('GetRace', function(context, name)
        local race = context.Target:GetAttribute('Race') or context.Target.Morrowind.RaceId or ''

        return string.lower(race) == string.lower(name)
    end)

    service:RegisterFunction('GetHealth', function(context)
        return context.Target:GetAttribute('Health') or 0
    end)

    service:RegisterFunction('GetStandingPC', function(context)
        return context.Actor ~= nil and context.Target ~= nil and GetDistance(context, 'player') <= 48
            and context.Actor.Position.Z >= context.Target.Position.Z
    end)

    service:RegisterFunction('GetSpell', function(context, id)
        return context:HasSpell(id)
    end)

    service:RegisterFunction('CellChanged', function(context)
        return context.CellChanged
    end)

    service:RegisterFunction('Xbox', function()
        return false
    end)
end
