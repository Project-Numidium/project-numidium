local services = Numidium.Services
local network = services.NetworkService
local frames = 0
local skipIntro = true
local introFrames = 0
local prepared = false
local checkedCamera = false
local snapshotSaved = false
local game = require('scripts.numidium-v2.game')
local worlds = network:GetSinglePlayerWorlds()

game.Initialize()
local title = game.StartTitle()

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
    assert(network:GetWorldName() == 'The Bitter Coast')
    assert(network:IsConnected() and not services.MenuService.IsGameRunning())
    prepared = true
    print('NEW_GAME_PREPARED')
end)

services.PlayerControlService.InputStep:Connect(function(state)
    if state.CameraEnabled then
        assert(state.InventoryEnabled == false)
        assert(services.CameraService.CurrentCamera.Mode == Numidium.Enum.CameraMode.FirstPerson)
        checkedCamera = true
    end
end)

services.RunService.PreRender:Connect(function()
    frames += 1

    if frames == 2 then
        if worlds[1] then
            assert(services.SaveService:GetWorlds()[1].Name == 'The Bitter Coast')
            title:OpenLoadDialog()
            local root = title.LoadWindow.Root

            assert(root:FindFirstDescendantByName('WorldPicker'))
            assert(not root:FindFirstDescendantByName('CharacterPicker'))
            assert(not root:FindFirstDescendantByName('NewCharacter'))
            assert(root:FindFirstDescendantByName('SaveRow1'))
            assert(not root:FindFirstDescendantByName('SaveRow2'), 'Expected only the manual save')
            title.LoadWindow.Back()
            local characters = services.SaveService:GetWorldCharacters(worlds[1])
            local snapshots = services.SaveService:GetSnapshots(worlds[1], characters[1].Id)
            assert(#characters == 1 and snapshots[1].Description == 'Prison ship')
            assert(services.SaveService:PlayWorld(worlds[1], characters[1].Id, snapshots[1].Id))
        else
            title:OnNewGame()
            local prompt = assert(title.WorldNameDialog)
            prompt.Accept:FireActivated({})
            assert(prompt.Error.Text ~= '' and not network:IsConnecting())
            assert(title:CloseActiveDialog() and not title.WorldNameDialog)
            title:OnNewGame()
        end
    elseif frames == 4 and not worlds[1] then
        local prompt = assert(title.WorldNameDialog)
        local hint = assert(prompt.Modal.Root:FindFirstDescendantByName('WorldNameHint'))

        assert(hint.TextWrapped and hint.AbsoluteSize.Y >= 40)
        assert(hint.AbsolutePosition.Y >= prompt.NameField.AbsolutePosition.Y + prompt.NameField.AbsoluteSize.Y)
        assert(not network:IsConnecting() and not network:IsConnected() and not title.StartingGame)
        prompt.NameField.Text = 'The Bitter Coast'
        print('NEW_GAME_REQUESTED')
        prompt.Accept:FireActivated({})
    elseif frames == 5 and not worlds[1] then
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
    elseif frames - introFrames == 230 and not worlds[1] then
        local save = assert(services.SaveService:SaveSnapshot('Prison ship', 'Manual'))

        save.Completed:Connect(function(result)
            assert(result == 'Saved', result)
            snapshotSaved = true
        end)
    elseif frames - introFrames == 300 and services.MenuService.IsGameRunning() then
        assert(worlds[1] or snapshotSaved, 'Expected a completed SQLite snapshot')
        assert(checkedCamera, 'Expected first-person controls on the prison ship')
        services.MenuService.ReturnToTitle()
    elseif frames - introFrames == 450 then
        assert(title.Root.Visible and services.RunService:GetGameState() == 'NoGame' and #network:GetSinglePlayerWorlds() == 1)
        print('RETURNED_TO_TITLE')
        services.MenuService.Quit()
    end
end)
