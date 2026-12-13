local UI = OpenMW.UI
local Alignment = OpenMW.Enum.Alignment
local LayoutVector = UI.LayoutVector
local Services = OpenMW.Services
local MenuService = Services.MenuService
local VFSService = Services.VFSService
local LocalizeMenu = Services.L10NService.GetContext('LuaV2Title')
local TextButton = require('scripts.omw-v2.ui.components.text_button')
local Layout = require('scripts.omw-v2.ui.layout')
local TitleActions = require('scripts.omw-v2.ui.title_actions')

local artwork = 'textures/menu_morrowind.dds'
local animatedBackground = 'video/menu_background.bik'
local credits = 'video/mw_credits.bik'
local titleMusic = 'music/special/morrowind title.mp3'
local fill = LayoutVector.new(1, 0, 1, 0)

local TitleScreen = {}
TitleScreen.__index = TitleScreen

function TitleScreen.new()
    local self = setmetatable({}, TitleScreen)
    self.HasMorrowind = Services.ContentService.HasFile('Morrowind.esm')
    self.HasArtwork = self.HasMorrowind and VFSService.FileExists(artwork)
    self.Started = false
    self.StartingGame = false

    self.Root = UI.Frame.new()
    self.Root.Size = fill

    self:CreateBackground()
    self:CreateActions()
    self:CreateSkipButton()
    self:CreateVersionLabel()

    return self
end

function TitleScreen:CreateBackground()
    local backdrop = UI.ImageLabel.new()
    backdrop.Source = 'black'
    backdrop.Size = fill
    backdrop.Parent = self.Root

    local art = Layout.Cell(self.Root)
    art.ZIndex = 1

    self.Background = UI.ImageLabel.new()
    self.Background.Source = if self.HasArtwork then artwork else ''
    self.Background.Visible = false
    self.Background.GridAlignSelf, self.Background.GridJustifySelf = Alignment.Center, Alignment.Center
    self.Background.Parent = art

    self.Video = UI.VideoFrame.new()
    self.Video.Size = fill
    self.Video.ZIndex = 2
    self.Video.Parent = self.Root
end

function TitleScreen:CreateActions()
    local area = Layout.Cell(self.Root, UI.Insets.new(0, 0, 0, 24))
    area.ZIndex = 3

    local showCredits = self.HasMorrowind and VFSService.FileExists(credits)
    self.Actions = TitleActions.new(self.HasMorrowind, showCredits)
    self.Actions.Root.Parent = area

    self.Actions.NewGame.Activated:Connect(function() self:OnNewGame() end)
    self.Actions.Load.Activated:Connect(function() self:OpenLoadDialog() end)
    self.Actions.Options.Activated:Connect(function() self:OpenOptions() end)

    if showCredits then
        self.Actions.Credits.Activated:Connect(function() self:PlayCredits() end)
    end

    self.Actions.Exit.Activated:Connect(function() MenuService.Quit() end)
end

function TitleScreen:CreateSkipButton()
    local area = Layout.Cell(self.Root, UI.Insets.new(0, 0, 24, 24))
    area.ZIndex = 4

    self.Skip = TextButton.new()
    self.Skip.Label.Text = LocalizeMenu('Skip')
    self.Skip.Root.Size = LayoutVector.new(0, 160, 0, 32)
    self.Skip.Root.GridAlignSelf, self.Skip.Root.GridJustifySelf = Alignment.End, Alignment.End
    self.Skip.Root.Visible = false
    self.Skip.Root.Parent = area

    self.Skip.Activated:Connect(function() self:FinishVideo() end)
    self.Skip.StateChanged:Connect(TitleActions.UpdateTextOpacity)
    TitleActions.UpdateTextOpacity(self.Skip)
end

function TitleScreen:CreateVersionLabel()
    local area = Layout.Cell(self.Root, UI.Insets.new(0, 0, 28, 9))
    area.ZIndex = 3

    self.Version = UI.TextLabel.new()
    self.Version.Text = MenuService.GetVersion()
    self.Version.TextAlignH = Alignment.End
    self.Version.GridAlignSelf, self.Version.GridJustifySelf = Alignment.End, Alignment.End
    self.Version.Parent = area
end

function TitleScreen:PlayForeground(path, onFinished)
    if path == '' or not VFSService.FileExists(path) then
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

function TitleScreen:PlayConfiguredVideo(key, stockPath, onFinished)
    local name = MenuService.GetFallback(key)
    local configured = 'video/' .. name
    local path = if name ~= '' and VFSService.FileExists(configured) then configured else stockPath

    self:PlayForeground(path, onFinished)
end

function TitleScreen:FinishVideo()
    local onFinished = self.AfterVideo

    if not onFinished then
        return
    end

    self.AfterVideo = nil
    self.Skip.Root.Visible = false
    self.Video.Source = ''

    onFinished(self)
end

function TitleScreen:ShowTitle()
    self.Actions.Root.Visible = true
    self.Skip.Root.Visible = false
    self.Actions:FocusDefault(MenuService.HasSaves())

    self.Video.Looped = true
    self.Video.Source = if VFSService.FileExists(animatedBackground) then animatedBackground else ''
end

function TitleScreen:PlayTheme()
    if self.HasMorrowind and VFSService.FileExists(titleMusic) then
        MenuService.PlayMusic(titleMusic)
    end
end

function TitleScreen:PlayIntro()
    self.Started = true
    self:PlayTheme()

    if self.HasMorrowind then
        self:PlayConfiguredVideo('Movies_Morrowind_Logo', 'video/mw_logo.bik', TitleScreen.ShowTitle)
    else
        self:PlayConfiguredVideo('Movies_Game_Logo', '', TitleScreen.ShowTitle)
    end
end

function TitleScreen:PlayCredits()
    MenuService.StopMusic()
    self:PlayForeground(credits, TitleScreen.OnCreditsFinished)
end

function TitleScreen:OnCreditsFinished()
    self:PlayTheme()
    self:ShowTitle()
end

function TitleScreen:OnNewGame()
    MenuService.StopMusic()

    local intro = if self.HasMorrowind then 'video/mw_intro.bik' else ''
    self:PlayConfiguredVideo('Movies_New_Game', intro, TitleScreen.StartNewGame)
end

function TitleScreen:StartNewGame()
    self.StartingGame = true
    self:ShowTitle()
    MenuService.NewGame()
end

function TitleScreen:OpenLoadDialog()
    local LoadDialog = require('scripts.omw-v2.ui.load_game.dialog')
    self.LoadWindow = LoadDialog.new()
    self.LoadWindow.Root.Parent = self.Root

    self.LoadWindow.Closed:Connect(function(restoreFocus) self:OnLoadClosed(restoreFocus) end)

    self.Actions.Root.Visible = false
    self.LoadWindow.Open()
end

function TitleScreen:OnLoadClosed(restoreFocus)
    self.LoadWindow = nil
    self.Actions.Root.Visible = true

    if restoreFocus then
        self.Actions:FocusDefault(MenuService.HasSaves())
    end
end

function TitleScreen:OpenOptions()
    if not self.OptionsWindow then
        local SettingsShell = require('scripts.omw-v2.ui.options.settings_shell')
        self.OptionsWindow = SettingsShell.new()
        self.OptionsWindow.Root.Parent = self.Root

        self.OptionsWindow.Closed:Connect(function(restoreFocus) self:OnOptionsClosed(restoreFocus) end)
    end

    self.Actions.Root.Visible = false
    self.OptionsWindow.Open()
end

function TitleScreen:OnOptionsClosed(restoreFocus)
    self.Actions.Root.Visible = true

    if restoreFocus then
        self.Actions.NewGame.Root:Focus()
    end
end

function TitleScreen:CloseActiveDialog()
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

function TitleScreen:OnKeyDown(event)
    if event.ScanCodeName == 'Escape' and MenuService.IsTitleVisible() and not self:CloseActiveDialog() then
        self:FinishVideo()
    end
end

function TitleScreen:OnGamepadButtonDown(event)
    if not MenuService.IsTitleVisible() then
        return
    end

    if event.ButtonName == 'b' or event.ButtonName == 'start' then
        self:CloseActiveDialog()
    elseif event.ButtonName == 'y' and self.LoadWindow then
        self.LoadWindow.OpenCharacterPicker()
    end
end

function TitleScreen:OnStateChanged()
    self.StartingGame = false

    if self.LoadWindow and not MenuService.IsTitleVisible() then
        self.LoadWindow.Close(false)
    end
end

function TitleScreen:UpdateLayout()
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

function TitleScreen:UpdatePlayback()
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

function TitleScreen:Update()
    self:UpdatePlayback()

    local playback = self.Video.PlaybackState
    local showArtwork = self.HasArtwork and not self.AfterVideo
        and (playback == 'Stopped' or playback == 'Failed' or playback == 'Ended')

    if self.Background.Visible ~= showArtwork then
        self.Background.Visible = showArtwork
    end

    local showVersion = self.AfterVideo == nil and not self.LoadWindow
        and not (self.OptionsWindow and self.OptionsWindow.IsOpen())

    if self.Version.Visible ~= showVersion then
        self.Version.Visible = showVersion
    end

    self.Actions.LoadRow.Visible = MenuService.HasSaves()
    self:UpdateLayout()
end

return table.freeze(TitleScreen)
