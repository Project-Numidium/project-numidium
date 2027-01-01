local function SetDisabled(context, disabled)
    context:SetDisabled(disabled)
end

return function(service, services, Vector3, WeatherService, CombatService, clock)
    local actors = services.MorrowindActorService
    local contacts = services.ContactService
    local nextSound = setmetatable({}, {__mode = 'k'})

    local function Hurt(context, rate, query)
        if not context.Target or context.DeltaTime <= 0 or rate == 0 then
            return
        end

        local amount = rate * context.DeltaTime
        local now = clock:GetAttribute('Seconds') or 0
        for _, actor in query(contacts, context.Target) do
            if actor:GetAttribute('Dead') or actor:GetAttribute('GodMode') then
                continue
            end

            if amount < 0 then
                local health = actor.Morrowind.Stats.Health
                health.Current = math.min(health.Maximum, health.Current - amount)
            elseif CombatService:ApplyDamage(actor, amount, nil, true) > 0 and now >= (nextSound[actor] or 0) then
                actors:PlaySound3D(actor, 'Health Damage')
                nextSound[actor] = now + 0.5
            end
        end
    end

    service:RegisterCommand('HurtStandingActor', function(context, rate)
        Hurt(context, rate, contacts.GetActorsStandingOn)
    end)

    service:RegisterCommand('HurtCollidingActor', function(context, rate)
        Hurt(context, rate, contacts.GetActorsTouching)
    end)

    service:RegisterFunction('GetCurrentWeather', function(context)
        local cell = context.Actor and context.Actor.Parent or context.Target and context.Target.Parent
        local region = cell and cell:GetAttribute('Region')
        local state = region and WeatherService:GetRegionWeather(region)

        return if state then state.Current.ScriptId else 0
    end)

    local function PlaySound(context, sound, volume, pitch)
        actors:PlaySound3D(context.Target, sound, volume, pitch)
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
        actors:SetPackage(context.Target, 'Travel', nil, Vector3.new(x, y, z))
    end)

    service:RegisterCommand('AIEscort', function(context, id, duration, x, y, z)
        actors:SetPackage(context.Target, 'Escort', context:Resolve(id), Vector3.new(x, y, z))
    end)

    service:RegisterCommand('AIWander', function(context, radius)
        actors:SetPackage(context.Target, 'Wander', nil, nil, radius)
    end)
end
