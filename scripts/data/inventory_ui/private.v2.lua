local Services = Numidium.Services
local network = Services.NetworkService
local frames = 0
local saveMap = false
local entered = false

Services.RunService.WorldEntered:Connect(function()
    entered = true
end)

network.ConnectionFailed:Connect(function(reason)
    print('Private world test failed', reason)
    Services.MenuService.Quit()
end)

Services.RunService.PreRender:Connect(function()
    -- The world UI starts its frame counter after loading, which can take many render frames.
    if frames >= 2 and (not entered or (saveMap and not Services.SaveService:CanSnapshot())) then
        return
    end

    frames += 1

    if frames == 2 then
        local saved = network:GetSinglePlayerWorlds()[1]
        network:StartSinglePlayer('Balmora, Guild of Mages', saved)
    elseif saveMap and frames == 400 then
        assert(Services.SaveService:SaveSnapshot('Map checkpoint', 'Manual'))
    elseif frames == 490 then
        Services.MenuService.Quit()
    end
end)
