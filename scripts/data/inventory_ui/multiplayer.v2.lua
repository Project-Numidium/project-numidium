local Services = Numidium.Services
local Menu = Services.MenuService
local Network = Services.NetworkService
local TitleScreen = require('scripts.numidium-v2.morrowind.ui.title_screen')
local title = TitleScreen.new()
local frame = 0
local played = false
local connectingFrames = 0

title:Mount()
title.Started = true
title:ShowTitle()

local function TestFrame()
    local controller = title.Multiplayer
    local view = controller.View

    -- Loading the host world can outlast the fixed UI animation delay.
    if (frame == 259 or frame == 649) and controller.State == 'Connecting' then
        connectingFrames += 1
        assert(connectingFrames < 900, 'Host connection timed out')
        return
    end

    connectingFrames = 0
    frame += 1

    if frame == 10 then
        title.Actions.Multiplayer:FireActivated({})
    elseif frame == 75 then
        assert(view.Join.Invite.Masked and view.Join.Port.Text == '25565')
        view.Join.Address.Text = 'invalid'
        view.Submit:FireActivated({})
        assert(view.Error.Text ~= '' and not controller.State)
        view.Join.Address.Text = '127.0.0.1'
        view.Join.View:FireActivated({})
    elseif frame == 105 then
        view:Back()
        view.HostTab:FireActivated({})
        view.Host.Name.Text = 'The Bitter Coast'
        view.Host.Port.Text = '25475'
    elseif frame == 175 then
        view.JoinTab:FireActivated({})
        assert(view.Join.Address.Text == '127.0.0.1')
        view.HostTab:FireActivated({})
        assert(view.Host.Name.Text == 'The Bitter Coast')
        view.Host:ChooseAddress('0.0.0.0')
        view.Submit:FireActivated({})
    elseif frame == 260 then
        assert(view.Picker and view.Dialogs.NameField, 'Missing first character prompt')
        view.Dialogs.NameField.Text = 'Velyn'
        view.Dialogs.Accept:FireActivated({})
    elseif frame == 410 then
        assert(Menu.IsGameRunning() and not title.Root.Visible and Services.UIService:IsInputCaptured(), 'Missing session window')
        assert(not Services.UIService:IsPaused(), 'The host menu must leave the simulation running')
        local info = Network:GetSessionInfo()
        assert(info.Name == 'The Bitter Coast' and info.IsHost and #info.Players == 1)
        assert(info.Players[1].Name == 'Velyn' and info.Players[1].IsLocal and info.Players[1].IsHost)
        assert(Network:GetInviteCode())
        played = true
        Network:SaveAndEnd()
    elseif frame == 505 then
        assert(played and title.Root.Visible and Services.RunService:GetGameState() == 'NoGame' and not Network:IsConnected())
        title.Actions.Multiplayer:FireActivated({})
        controller.View.HostTab:FireActivated({})
        local worlds = Network:GetWorlds()
        assert(worlds[1].Name == 'The Bitter Coast' and not worlds[1].IsPrivate)
        controller.View.Host:Select(worlds[1])
    elseif frame == 580 then
        view.Submit:FireActivated({})
    elseif frame == 650 then
        assert(view.Picker and view.Picker.Selected)
        assert(Network:GetCharacters()[1].Name == 'Velyn')
        view.Picker:Back()
        view.Dialogs.Accept:FireActivated({})
    elseif frame == 690 then
        assert(view.Window.Visible and not Network:IsHosting())
        view:Back()
        assert(title.Actions.Root.Visible)
        print('MULTIPLAYER_PASSED')
        Menu.Quit()
    end
end

Services.RunService.PreRender:Connect(function()
    local success, failure = pcall(TestFrame)

    if not success then
        print('MENU_FAILED', frame, failure)
        Menu.Quit()
    end
end)
