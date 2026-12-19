local SoundService = Numidium.Services.SoundService
local ActivationSounds = {}

function ActivationSounds.Mount()
    local activation = Numidium.Services.ActivationService
    local soundEvent = Numidium.Services.ReplicationService:GetEvent('Numidium.Sound3D')

    activation.TravelStarting:Connect(ActivationSounds.OnTravelStarting)
    activation.Activated:Connect(ActivationSounds.OnActivated)
    soundEvent.OnClientEvent:Connect(ActivationSounds.OnSound3D)
end

function ActivationSounds.OnSound3D(source, soundId, volume, pitch)
    if source:IsA('Actor') and source.Animator then
        SoundService:PlaySoundOn(soundId, source, volume, pitch)
    else
        SoundService:PlaySoundAt(soundId, source.Position, volume, pitch)
    end
end

function ActivationSounds.OnTravelStarting(target)
    if not target:IsA('Door') or not target.Record then
        return
    end

    local door = target.Record

    -- The listener will leave the source cell, so let the sound follow the traveller.
    if door.OpenSoundId and door.OpenSoundId ~= '' then
        SoundService.playSound(door.OpenSoundId)
    end
end

function ActivationSounds.OnActivated(event)
    if event.TargetType ~= 'Door' or not event.Record then
        return
    end

    local door = event.Record

    local soundId

    if event.Action == 'Open' or event.Action == 'Travel' then
        soundId = door.OpenSoundId
    elseif event.Action == 'Close' then
        soundId = door.CloseSoundId
    end

    if not soundId or soundId == '' then
        return
    end

    local player = Numidium.Services.PlayerService.LocalPlayer

    if event.Action == 'Travel' and player and event.ActorId == player.Actor.Id then
        return
    end

    SoundService:PlaySoundAt(soundId, event.Position)
end

return ActivationSounds
