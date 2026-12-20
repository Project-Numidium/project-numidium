local UI = Numidium.UI
local Alignment = Numidium.Enum.Alignment
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local MenuService = Services.MenuService
local RunService = Services.RunService
local NetworkService = Services.NetworkService
local UserInputService = Services.UserInputService
local VFSService = Services.VFSService
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local TextButton = require('scripts.numidium-v2.ui.components.text_button')
local Layout = require('scripts.numidium-v2.ui.layout')
local TitleColumn = require('scripts.numidium-v2.ui.title_column')

local fill = LayoutVector.new(1, 0, 1, 0)

local TitleMenu = {}
TitleMenu.__index = TitleMenu

function TitleMenu.new(actions, dialogs, media, startingCell)
    local self = setmetatable({}, TitleMenu)
    self.Actions = actions
    self.Dialogs = dialogs
    self.Media = media
    self.StartingCell = startingCell
    self.HasArtwork = media.Artwork ~= nil and VFSService.FileExists(media.Artwork)
    self.Started = false
    self.StartingGame = false
    self.PreparingNewGame = false

    self.Root = UI.Frame.new()
    self.Root.Size = fill
    self.Root.Visible = false

    self:CreateBackground()
    self:CreateActions()
    self:CreateSkipButton()
    self:CreateVersionLabel()

    return self
end

function TitleMenu:Mount()
    self.Root.Parent = UI.Root

    self:RefreshWorlds()

    if NetworkService then
        NetworkService:SetStartingCell(self.StartingCell)

        if self.Actions.Multiplayer then
            local Multiplayer = require('scripts.numidium-v2.ui.multiplayer')
            self.Multiplayer = Multiplayer.new(self)
        end
        NetworkService.WorldPrepared:Connect(function() self:OnWorldPrepared() end)
        NetworkService.ConnectionFailed:Connect(function(reason)
            if self.Multiplayer and self.Multiplayer:OnDisconnect(reason) then
                return
            end

            self:RestoreTitle()
            self.Version.Text = reason
            print('World could not start', reason)
        end)
        NetworkService.Disconnected:Connect(function(reason)
            if self.Multiplayer then
                self.Multiplayer:OnDisconnect(reason)
            end

            if self.PreparingNewGame then
                self:RestoreTitle()
            end

            self.StartingGame = false
            self:RefreshWorlds()
        end)
    end

    self.Connections = {
        Frame = Numidium.Events.OnFrame:Connect(function() self:OnFrame() end),
        State = RunService.GameStateChanged:Connect(function() self:OnStateChanged() end),
        Entered = RunService.WorldEntered:Connect(function() self:Hide() end),
        Keyboard = UserInputService.KeyDown:Connect(function(event) self:OnKeyDown(event) end),
        Gamepad = UserInputService.GamepadButtonDown:Connect(function(event) self:OnGamepadButtonDown(event) end),
    }
end

function TitleMenu:OnFrame()
    if RunService:GetGameState() ~= 'NoGame' then
        self:Hide()
        return
    end

    self:Show()
    local success, message = pcall(self.Update, self)

    if not success then
        for _, connection in self.Connections do
            connection:Disconnect()
        end

        self.Root:Destroy()
        error(message)
    end
end

function TitleMenu:CreateBackground()
    local backdrop = UI.ImageLabel.new()
    backdrop.Source = 'black'
    backdrop.Size = fill
    backdrop.Parent = self.Root

    local art = Layout.Cell(self.Root)
    art.ZIndex = 1

    self.Background = UI.ImageLabel.new()
    self.Background.Source = if self.HasArtwork then self.Media.Artwork else ''
    self.Background.Visible = false
    self.Background.GridAlignSelf, self.Background.GridJustifySelf = Alignment.Center, Alignment.Center
    self.Background.Parent = art

    self.Video = UI.VideoFrame.new()
    self.Video.Size = fill
    self.Video.ZIndex = 2
    self.Video.Parent = self.Root
end

function TitleMenu:CreateActions()
    local area = Layout.Cell(self.Root, UI.Insets.new(0, 0, 0, 24))
    area.ZIndex = 3

    self.Actions.Root.Parent = area

    self.Actions.NewGame.Activated:Connect(function() self:OnNewGame() end)
    self.Actions.Load.Activated:Connect(function() self:OpenLoadDialog() end)
    self.Actions.Options.Activated:Connect(function() self:OpenOptions() end)

    if self.Actions.Credits then
        self.Actions.Credits.Activated:Connect(function() self:PlayCredits() end)
    end

    self.Actions.Exit.Activated:Connect(function() MenuService.Quit() end)
end

function TitleMenu:CreateSkipButton()
    local area = Layout.Cell(self.Root, UI.Insets.new(0, 0, 24, 24))
    area.ZIndex = 4

    self.Skip = TextButton.new()
    self.Skip.Label.Text = LocalizeMenu('Skip')
    self.Skip.Root.Size = LayoutVector.new(0, 160, 0, 32)
    self.Skip.Root.GridAlignSelf, self.Skip.Root.GridJustifySelf = Alignment.End, Alignment.End
    self.Skip.Root.Visible = false
    self.Skip.Root.Parent = area

    self.Skip.Activated:Connect(function() self:FinishVideo() end)
    self.Skip.StateChanged:Connect(TitleColumn.UpdateTextOpacity)
    TitleColumn.UpdateTextOpacity(self.Skip)
end

function TitleMenu:CreateVersionLabel()
    local area = Layout.Cell(self.Root, UI.Insets.new(0, 0, 28, 9))
    area.ZIndex = 3

    self.Version = UI.TextLabel.new()
    self.Version.Text = MenuService.GetVersion()
    self.Version.TextAlignH = Alignment.End
    self.Version.GridAlignSelf, self.Version.GridJustifySelf = Alignment.End, Alignment.End
    self.Version.Parent = area
end

function TitleMenu:PlayForeground(path, onFinished)
    if not path or path == '' or not VFSService.FileExists(path) then
        onFinished(self)
        return
    end

    self.AfterVideo = onFinished
    self.Actions.Root.Visible = false
    self.Skip.Root.Visible = true
    self.Skip.Root:Focus()

    self.Video.Looped = false
    self.Video.Source = path
end

function TitleMenu:PlayConfiguredVideo(key, stockPath, onFinished)
    local name = MenuService.GetFallback(key)
    local configured = 'video/' .. name
    local path = if name ~= '' and VFSService.FileExists(configured) then configured else stockPath

    self:PlayForeground(path, onFinished)
end

function TitleMenu:FinishVideo()
    local onFinished = self.AfterVideo

    if not onFinished then
        return
    end

    self.AfterVideo = nil
    self.Skip.Root.Visible = false
    self.Video.Source = ''

    onFinished(self)
end

function TitleMenu:ShowTitle()
    self.Actions.Root.Visible = true
    self.Skip.Root.Visible = false
    self.Actions:FocusDefault(self.HasSaves)

    self.Video.Looped = true
    local background = self.Media.Background
    self.Video.Source = if background and VFSService.FileExists(background) then background else ''
end

function TitleMenu:PlayTheme()
    local titleMusic = self.Media.Music

    if titleMusic and VFSService.FileExists(titleMusic) then
        MenuService.PlayMusic(titleMusic)
    end
end

function TitleMenu:PlayIntro()
    self.Started = true
    self:PlayTheme()

    self:PlayConfiguredVideo(self.Media.LogoSetting, self.Media.Logo, TitleMenu.ShowTitle)
end

function TitleMenu:PlayCredits()
    MenuService.StopMusic()
    self:PlayForeground(self.Media.Credits, TitleMenu.OnCreditsFinished)
end

function TitleMenu:OnCreditsFinished()
    self:PlayTheme()
    self:ShowTitle()
end

function TitleMenu:OnNewGame()
    if self.StartingGame or self.WorldNameDialog then
        return
    end

    if not NetworkService then
        self:PrepareGame()
        return
    end

    self.WorldNameDialog = self.Dialogs.CreateWorldNameDialog(self.Root, function(name)
        self.WorldNameDialog = nil
        self:PrepareGame(name)
    end, function()
        self.WorldNameDialog = nil
        self.Actions.NewGame.Root:Focus()
    end)
end

function TitleMenu:PrepareGame(name)
    MenuService.StopMusic()
    self.StartingGame = true
    self.Actions.Root.Visible = false
    self.Version.Text = MenuService.GetVersion()
    self.Video.Source = ''

    if NetworkService then
        self.PreparingNewGame = true
        NetworkService:PrepareNewGame(name)
    else
        self:PlayNewGameIntro()
    end
end

function TitleMenu:PlayNewGameIntro()
    if self.Media.IntroSetting then
        self:PlayConfiguredVideo(self.Media.IntroSetting, self.Media.Intro, TitleMenu.StartNewGame)
    else
        self:PlayForeground(self.Media.Intro, TitleMenu.StartNewGame)
    end
end

function TitleMenu:OnWorldPrepared()
    if self.PreparingNewGame then
        self:PlayNewGameIntro()
    end
end

function TitleMenu:StartNewGame()
    if NetworkService then
        NetworkService:EnterWorld()
    else
        MenuService.NewGame()
    end
end

function TitleMenu:RestoreTitle()
    self.PreparingNewGame = false
    self.StartingGame = false
    self.AfterVideo = nil
    self:ShowTitle()
end

function TitleMenu:RefreshWorlds()
    self.Worlds = if NetworkService then Numidium.Services.SaveService:GetWorlds() else {}
    self.HasSaves = #self.Worlds > 0
end

function TitleMenu:OpenLoadDialog()
    self.LoadWindow = self.Dialogs.CreateLoadDialog()
    self.LoadWindow.Root.Parent = self.Root

    self.LoadWindow.Closed:Connect(function(restoreFocus) self:OnLoadClosed(restoreFocus) end)

    self.Actions.Root.Visible = false
    self.LoadWindow.Open()
end

function TitleMenu:OnLoadClosed(restoreFocus)
    self.LoadWindow = nil
    self.Actions.Root.Visible = true

    if restoreFocus then
        self.Actions:FocusDefault(self.HasSaves)
    end
end

function TitleMenu:OpenOptions()
    if not self.OptionsWindow then
        self.OptionsWindow = self.Dialogs.CreateOptions()
        self.OptionsWindow.Root.Parent = self.Root

        self.OptionsWindow.Closed:Connect(function(restoreFocus) self:OnOptionsClosed(restoreFocus) end)
    end

    self.Actions.Root.Visible = false
    self.OptionsWindow.Open()
end

function TitleMenu:OnOptionsClosed(restoreFocus)
    self.Actions.Root.Visible = true

    if restoreFocus then
        self.Actions.NewGame.Root:Focus()
    end
end

function TitleMenu:CloseActiveDialog()
    if self.WorldNameDialog then
        return self.WorldNameDialog:Back()
    end

    if self.Multiplayer and self.Multiplayer.View then
        self.Multiplayer.View:Back()
        return true
    end

    if self.LoadWindow then
        self.LoadWindow.Back()
        return true
    end

    if self.OptionsWindow and self.OptionsWindow.IsOpen() then
        self.OptionsWindow.Back()
        return true
    end

    return false
end

function TitleMenu:OnKeyDown(event)
    if event.ScanCodeName == 'Escape' and self.Root.Visible and not self:CloseActiveDialog() then
        self:FinishVideo()
    end
end

function TitleMenu:OnGamepadButtonDown(event)
    if not self.Root.Visible then
        return
    end

    if event.ButtonName == 'b' or event.ButtonName == 'start' then
        self:CloseActiveDialog()
    elseif event.ButtonName == 'y' and self.LoadWindow and self.LoadWindow.OpenWorldPicker then
        self.LoadWindow.OpenWorldPicker()
    end
end

function TitleMenu:Show()
    if self.Root.Visible then
        return
    end

    self.Root.Visible = true
    self.Capture = Services.UIService:CaptureInput(self.Root, {CursorMode = Numidium.Enum.CursorMode.Free})
end

function TitleMenu:Hide()
    if not self.Root.Visible then
        return
    end

    if self.WorldNameDialog then
        self.WorldNameDialog:Close()
        self.WorldNameDialog = nil
    end

    if self.LoadWindow then
        self.LoadWindow.Close(false)
    end

    if self.OptionsWindow and self.OptionsWindow.IsOpen() then
        self.OptionsWindow.Close(false)
    end

    self.Video.Source = ''
    self.Root.Visible = false
    self.Capture:Release()
    self.Capture = nil
end

function TitleMenu:OnStateChanged()
    self.StartingGame = false
    self.PreparingNewGame = false

    if RunService:GetGameState() ~= 'NoGame' then
        self:Hide()
        return
    end

    self:Show()
    self:RefreshWorlds()

    if not (self.Multiplayer and self.Multiplayer.View) then
        self:ShowTitle()
    end
end

function TitleMenu:UpdateLayout()
    local width, height = UI.GetViewportSize()

    if width == self.LastWidth and height == self.LastHeight then
        return
    end

    self.LastWidth, self.LastHeight = width, height
    self.Actions.Root.Size = LayoutVector.new(0, math.min(width, 300), 0, 0)

    if self.HasArtwork then
        local x = math.max(0, math.floor((width - height * 4 / 3) / 2))
        local y = math.max(0, math.floor((height - width * 3 / 4) / 2))

        self.Background.Size = LayoutVector.new(0, width - 2 * x, 0, height - 2 * y)
    end

    local versionWidth = math.min(math.max(0, width - 28), 280)
    self.Version.Size = LayoutVector.new(0, versionWidth, 0, 40)
end

function TitleMenu:UpdatePlayback()
    if not self.Started then
        self:PlayIntro()
    elseif self.AfterVideo then
        local playback = self.Video.PlaybackState

        if playback == 'Ended' or playback == 'Failed' then
            self:FinishVideo()
        end
    elseif not self.StartingGame and not MenuService.IsMusicPlaying() then
        self:PlayTheme()
    end
end

function TitleMenu:Update()
    self:UpdatePlayback()

    local playback = self.Video.PlaybackState
    local showArtwork = self.HasArtwork and not self.AfterVideo and not self.StartingGame
        and (playback == 'Stopped' or playback == 'Failed' or playback == 'Ended')

    if self.Background.Visible ~= showArtwork then
        self.Background.Visible = showArtwork
    end

    local showVersion = self.AfterVideo == nil and not self.LoadWindow and not self.StartingGame
        and not (self.Multiplayer and self.Multiplayer.View)
        and not (self.OptionsWindow and self.OptionsWindow.IsOpen())

    if self.Version.Visible ~= showVersion then
        self.Version.Visible = showVersion
    end

    self.Actions.LoadRow.Visible = self.HasSaves
    self:UpdateLayout()
end

return table.freeze(TitleMenu)
