local Services = Numidium.Services
local controls = Services.PlayerControlService
local frame = 0

controls.InputStep:Connect(function(state)
    if not state.Enabled then
        return
    end

    frame += 1

    if frame == 5 or frame == 155 then
        local camera = Services.CameraService.CurrentCamera
        local mode = if frame == 5 then Numidium.Enum.CameraMode.ThirdPerson else Numidium.Enum.CameraMode.FirstPerson

        camera.PrimaryMode = mode
        camera.Mode = mode
    end

    controls:RequestMovement({
        Forward = if frame >= 103 and frame < 132 then 1 else 0,
        Right = 0,
        Run = false,
        Sneak = false,
        Jump = false,
        Yaw = if frame >= 165 and frame < 185 then state.Yaw + 0.04 else nil,
    })

    controls:RequestActions({
        Stance = if frame == 20 then 'Weapon' elseif frame == 195 then 'Nothing' elseif frame == 265 then 'Weapon' else nil,
        Use = frame >= 100 and frame < 132,
        AttackType = 'slash',
    })
end)
