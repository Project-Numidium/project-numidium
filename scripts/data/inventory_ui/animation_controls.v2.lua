-- Drive the hosted test character through the regular control and prediction path.
local Services = Numidium.Services
local controls = Services.PlayerControlService
local frame = 0

controls.InputStep:Connect(function(state)
    if not state.Enabled then
        return
    end

    frame += 1

    if frame == 5 or frame == 333 then
        local camera = Services.CameraService.CurrentCamera
        local mode = if frame == 5 then Numidium.Enum.CameraMode.ThirdPerson else Numidium.Enum.CameraMode.FirstPerson

        camera.PrimaryMode = mode
        camera.Mode = mode
    end

    controls:RequestMovement({
        Forward = if frame >= 10 and frame < 38 then 1 elseif frame >= 38 and frame < 54 then -1 else 0,
        Right = 0,
        Run = frame >= 38 and frame < 54,
        Sneak = frame >= 58 and frame < 82,
        Jump = false,
    })

    controls:RequestActions({
        Stance = if frame == 85 then 'Weapon' elseif frame == 301 then 'Spell' else nil,
        -- Press again while the first swing is still playing, then hold through recovery.
        Use = (frame >= 117 and frame < 161) or (frame >= 170 and frame < 250),
        AttackType = 'slash',
    })
end)
