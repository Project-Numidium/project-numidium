local services = OpenMW.Services
local network = services.NetworkService
local frames = 0
local skipIntro = true
local introFrames = 0
local prepared = false
local checkedCamera = false
local title = require('scripts.omw-v2.morrowind.ui.title_screen').new()
local worlds = network:GetSinglePlayerWorlds()
title:Mount()
title.Started = true

network.ConnectionFailed:Connect(function(reason)
    print('Private test failed', reason)
    services.MenuService.Quit()
end)

network.Connected:Connect(function()
    if worlds[1] then
        assert(network:GetWorldId() == worlds[1])
        print('RESUMED_WORLD')
    end
end)

network.WorldPrepared:Connect(function()
    assert(not worlds[1] and not prepared)
    assert(network:IsConnected() and not services.MenuService.IsGameRunning())
    prepared = true
    print('NEW_GAME_PREPARED')
end)

services.PlayerControlService.InputStep:Connect(function(state)
    if state.CameraEnabled then
        assert(state.InventoryEnabled == false)
        assert(services.CameraService.CurrentCamera.Mode == OpenMW.Enum.CameraMode.FirstPerson)
        checkedCamera = true
    end
end)

services.RunService.PreRender:Connect(function()
    frames += 1

    if frames == 2 then
        if worlds[1] then
            title:OpenLoadDialog()
            title.LoadWindow.Back()
            title:StartWorld(worlds[1])
        else
            print('NEW_GAME_REQUESTED')
            title:OnNewGame()
        end
    elseif frames == 3 and not worlds[1] then
        print('NEW_GAME_NEXT_FRAME')
    elseif title.AfterVideo then
        assert(prepared and not checkedCamera)
        assert(network:IsConnected() and not services.MenuService.IsGameRunning())
        assert(not title.Actions.Root.Visible and not title.Background.Visible)
        introFrames += 1

        if introFrames == 42 then
            print('NEW_GAME_INTRO')
            if skipIntro then
                title:FinishVideo()
            end
        end
    elseif frames - introFrames == 300 and services.MenuService.IsGameRunning() then
        assert(checkedCamera, 'Expected first-person controls on the prison ship')
        services.MenuService.ReturnToTitle()
    elseif frames - introFrames == 450 then
        assert(title.Root.Visible and services.RunService:GetGameState() == 'NoGame' and #network:GetSinglePlayerWorlds() == 1)
        print('RETURNED_TO_TITLE')
        services.MenuService.Quit()
    end
end)
