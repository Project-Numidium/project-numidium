local function SetDisabled(context, disabled)
    context:SetDisabled(disabled)
end

return function(service, simulation, Vector3, WeatherService)
    service:RegisterFunction('GetCurrentWeather', function(context)
        local cell = context.Actor and context.Actor.Parent or context.Target and context.Target.Parent
        local region = cell and cell:GetAttribute('Region')
        local state = region and WeatherService:GetRegionWeather(region)

        return if state then state.Current.ScriptId else 0
    end)

    local function PlaySound(context, sound, volume, pitch)
        simulation:PlaySound3D(context.Target, sound, volume, pitch)
    end

    local function PlayLoop(context, sound, volume, pitch)
        local target = context.Target

        target:SetAttribute('LoopVolume', volume or 1, true)
        target:SetAttribute('LoopPitch', pitch or 1, true)
        target:SetAttribute('LoopSound', sound, true)
    end

    service:RegisterCommand('PlaySound3D', PlaySound)
    service:RegisterCommand('PlaySound3DVP', PlaySound)
    service:RegisterCommand('PlayLoopSound3D', PlayLoop)
    service:RegisterCommand('PlayLoopSound3DVP', PlayLoop)

    service:RegisterCommand('StopSound', function(context, sound)
        if context.Target:GetAttribute('LoopSound') == sound then
            context.Target:SetAttribute('LoopSound', nil, true)
        end
    end)

    service:RegisterFunction('GetSoundPlaying', function(context, sound)
        return context.Target:GetAttribute('LoopSound') == sound
    end)

    service:RegisterCommand('StartScript', function(context, name)
        context:SetRunning(name, true)
    end)

    service:RegisterCommand('StopScript', function(context, name)
        context:SetRunning(name, false)
    end)

    service:RegisterCommand('PositionCell', function(context, x, y, z, yaw, cell)
        context:Travel(x, y, z, yaw, cell)
    end)

    service:RegisterCommand('Activate', function(context)
        context:Activate()
    end)

    service:RegisterCommand('Disable', function(context)
        SetDisabled(context, true)
    end)

    service:RegisterCommand('Enable', function(context)
        SetDisabled(context, false)
    end)

    service:RegisterCommand('Unlock', function(context)
        local target = context.Target

        if target:GetAttribute('Locked') then
            -- TES3 keeps the previous difficulty as a negative level on an unlocked reference.
            local level = target:GetAttribute('LockLevel') or 0

            target:SetAttribute('LockLevel', -level, true)
            target:SetAttribute('Locked', false, true)
        end
    end)

    service:RegisterCommand('SetHello', function(context, value)
        context.Target:SetAttribute('Hello', value)
    end)

    service:RegisterCommand('ChangeWeather', function(context, region, weather)
        local state = WeatherService:GetRegionWeather(region)
        local profile = WeatherService:GetProfiles()[weather + 1]

        if state and profile then
            state:TransitionTo(profile)
        end
    end)

    service:RegisterCommand('ModRegion', function(context, region, ...)
        local state = WeatherService:GetRegionWeather(region)

        if not state then
            return
        end

        local args = {...}
        local chances = {}

        for index, profile in WeatherService:GetProfiles() do
            chances[profile.RecordId] = math.clamp(args[index] or 0, 0, 100)
        end

        state:SetChances(chances)
    end)

    service:RegisterCommand('AITravel', function(context, x, y, z)
        simulation:SetPackage(context.Target, 'Travel', nil, Vector3.new(x, y, z))
    end)

    service:RegisterCommand('AIEscort', function(context, id, duration, x, y, z)
        simulation:SetPackage(context.Target, 'Escort', context:Resolve(id), Vector3.new(x, y, z))
    end)

    service:RegisterCommand('AIWander', function(context, radius)
        simulation:SetPackage(context.Target, 'Wander', nil, nil, radius)
    end)
end
