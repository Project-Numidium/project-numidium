local Services = Numidium.Services
local NetworkService = Services.NetworkService
local frames = 0
local connectedAt

NetworkService.Connected:Connect(function()
    -- The test needs a full set of input frames after the host finishes loading.
    connectedAt = frames
    NetworkService:EnterWorld()
end)

NetworkService.ConnectionFailed:Connect(function(reason)
    print('Network test failed', reason)
    Services.MenuService.Quit()
end)

Services.RunService.PreRender:Connect(function()
    frames += 1

    if frames == 2 then
        local saved = NetworkService:GetWorlds()[1]
        NetworkService:Host(25473, 'Balmora, Guild of Mages', if saved then saved.Id else nil)
    elseif connectedAt and frames == 270 + connectedAt then
        Services.MenuService.Quit()
    elseif not connectedAt and frames == 900 then
        Services.MenuService.Quit()
    end
end)
