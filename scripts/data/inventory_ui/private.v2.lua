local Services = Numidium.Services
local network = Services.NetworkService
local frames = 0

network.ConnectionFailed:Connect(function(reason)
    print('Private world test failed', reason)
    Services.MenuService.Quit()
end)

Services.RunService.PreRender:Connect(function()
    frames += 1

    if frames == 2 then
        local saved = network:GetSinglePlayerWorlds()[1]
        network:StartSinglePlayer('Balmora, Guild of Mages', saved)
    elseif frames == 490 then
        Services.MenuService.Quit()
    end
end)
