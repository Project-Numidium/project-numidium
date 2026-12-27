local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local Menu = Services.MenuService
local Input = Services.UserInputService
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')
local TitleActions = require('scripts.numidium-v2.oblivion.ui.title_actions')
local VideoSequence = require('scripts.numidium-v2.ui.video_sequence')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')
local Localize = Services.L10NService.GetContext('LuaV2Title')

local fill = LayoutVector.new(1, 0, 1, 0)
local logo = 'video/Oblivion iv logo.bik'
local map = 'video/Map loop.bik'
local credits = 'video/CreditsMenu.bik'
local newGameIntro = 'video/OblivionIntro.bik'
local music = 'music/special/tes4title.mp3'

local TitleScreen = {}
TitleScreen.__index = TitleScreen

local function Image(parent, path)
    local image = UI.ImageLabel.new()
    image.Source = path
    image.Size = fill
    image.Parent = parent

    return image
end

function TitleScreen.new()
    local self = setmetatable({}, TitleScreen)
    self.Root = UI.Frame.new()
    self.Root.Name = 'OblivionTitle'
    self.Root.Size = fill

    self.Background = Image(self.Root, Theme.Background)
    self.Video = UI.VideoFrame.new()
    self.Video.Size = fill
    self.Video.Stretch = true
    self.Video.ZIndex = 1
    self.Video.Parent = self.Root

    self.Overlay = UI.Frame.new()
    self.Overlay.Size = fill
    self.Overlay.ZIndex = 2
    self.Overlay.Visible = false
    self.Overlay.Parent = self.Root

    self.Logo = Image(self.Overlay, Theme.Logo)
    self.Transition = Image(self.Overlay, Theme.Transition)
    self.Transition.ZIndex = 1

    self.Version = UI.TextLabel.new()
    self.Version.Text = Menu.GetVersion():match('^[^\r\n]+') or ''
    self.Version.Font = Theme.GetSmallFont()
    self.Version.TextColor = Theme.Version
    self.Version.Parent = self.Overlay

    self.MusicEnabled = Services.VFSService.FileExists(music)
    self.MusicRetry = 0
    self.Actions = TitleActions.new(self.Overlay, {
        Options = function() self:ShowOptions(true) end,
        Credits = if Services.VFSService.FileExists(credits) then function() self:PlayCredits() end else nil,
        Exit = function() self:RequestExit() end,
    })

    self.Intro = VideoSequence.new(self.Video, {logo}, function() self:ShowTitle() end)
    self.Credits = VideoSequence.new(self.Video, {credits}, function() self:ShowTitle() end)
    self.NewGameIntro = VideoSequence.new(self.Video, {newGameIntro}, function() self:EnterGame() end)
    self:CreateOptions()
    return self
end

function TitleScreen:BindSession(network)
    self.Network = network
    local button = self.Actions.ByName.New

    button.SetEnabled(true)
    button.Root.Selectable = true
    button.Activated:Connect(function() self:PrepareGame(Localize('NewGame')) end)
    network.WorldPrepared:Connect(function() self:OnWorldPrepared() end)
    network.ConnectionFailed:Connect(function(reason) self:RestoreTitle(reason) end)
    network.Disconnected:Connect(function()
        -- Once entered, WorldLeft restores input after the old scope has released its captures.
        if self.Root.Visible then
            self:RestoreTitle()
        end
    end)
    Services.RunService.WorldEntered:Connect(function() self:Hide() end)
    Services.RunService.WorldLeft:Connect(function() self:RestoreTitle() end)
end

function TitleScreen:PrepareGame(name)
    if self.StartingGame or not self.Overlay.Visible then
        return
    end

    self.StartingGame = 'Preparing'
    self.Overlay.Visible = false
    self.Video.Source = ''
    Menu.StopMusic()
    self.Network:PrepareNewGame(name)
end

function TitleScreen:OnWorldPrepared()
    if self.StartingGame == 'Preparing' then
        self.StartingGame = 'Intro'
        self.NewGameIntro:Play()
    end
end

function TitleScreen:EnterGame()
    if self.StartingGame == 'Intro' then
        self.StartingGame = 'Entering'
        self.Network:EnterWorld()
    end
end

function TitleScreen:Hide()
    if not self.Root.Visible then
        return
    end

    self.NewGameIntro:Cancel()
    self.Video.Source = ''
    self.Root.Visible = false
    self.Capture:Release()
    self.Capture = nil
end

function TitleScreen:RestoreTitle(reason)
    if not self.StartingGame and self.Root.Visible then
        return
    end

    if reason then
        print('World could not start', reason)
    end

    self.StartingGame = nil
    self.NewGameIntro:Cancel()

    if not self.Root.Visible then
        self.Root.Visible = true
        self.Capture = Services.UIService:CaptureInput(self.Root, {CursorMode = Numidium.Enum.CursorMode.Free})
    end

    self:ShowTitle()
end

function TitleScreen:RequestExit()
    if not self.ExitDialog then
        local Confirmation = require('scripts.numidium-v2.oblivion.ui.components.confirmation')

        self.ExitDialog = Confirmation.new(self.Root)
        self.ExitDialog.Confirm.ClickSound = Theme.Sounds.Cancel
        self.ExitDialog.Confirmed:Connect(Menu.Quit)
    end

    self.ExitDialog:Open(Localize('ExitGamePrompt'), Localize('ExitGame'))
end

function TitleScreen:CreateOptions()
    local button = Button.new('TitleMusic', '')
    button.Root.Visible = false
    button.Root.Parent = self.Overlay
    button.Activated:Connect(function()
        self.MusicEnabled = not self.MusicEnabled
        self.MusicRetry = 0

        if not self.MusicEnabled then
            Menu.StopMusic()
        end

        self:ShowOptions(false)
    end)
    self.MusicButton = button
end

function TitleScreen:ShowOptions(open)
    self.Actions.Root.Visible = not open
    self.MusicButton.Root.Visible = open

    if open then
        self.MusicButton.Label.Text = Localize(if self.MusicEnabled then 'MuteTitleMusic' else 'PlayTitleMusic')
        self:ResizeOptions()
        self.MusicButton.Root:Focus()
    else
        self.Actions:Navigate('Right')
    end
end

function TitleScreen:PlayCredits()
    Menu.StopMusic()
    self.Overlay.Visible = false
    self.Credits:Play()
end

function TitleScreen:ShowTitle()
    self.Fade = 0
    self.Transition.Opacity = 1
    self.Overlay.Visible = true
    self.MusicRetry = 0
    self.Video.Looped = true
    self.Video.Source = if Services.VFSService.FileExists(map) then map else ''
    self.Actions:Navigate('Right')
end

function TitleScreen:Resize()
    local width, height = UI.GetViewportSize()

    if self.Width == width and self.Height == height then
        return
    end

    self.Width, self.Height = width, height
    local scale = math.min(width / 1280, height / 960)

    local function Pixels(value)
        return math.round(value * scale)
    end

    self.Logo.Size = LayoutVector.new(0, Pixels(748), 0, Pixels(159))
    self.Logo.Position = LayoutVector.new(0.5, Pixels(-371), 0.25, Pixels(22.5))
    self.Transition.Size = LayoutVector.new(0, Pixels(760), 0, Pixels(169))
    self.Transition.Position = LayoutVector.new(0.5, Pixels(-376), 0.25, Pixels(17.5))

    self.Version.TextSize = math.max(9, math.floor(14 * scale))
    self.Version.Position = LayoutVector.new(0, Pixels(10), 1, -math.max(15, Pixels(25)))
    self.Version.Size = LayoutVector.new(1, 0, 0, math.max(12, Pixels(20)))

    self.Actions:Resize(width, height)

    if self.MusicButton.Root.Visible then
        self:ResizeOptions()
    end

    if self.ExitDialog and self.ExitDialog.Root.Visible then
        self.ExitDialog:Resize(width, height)
    end
end

function TitleScreen:ResizeOptions()
    local scale = math.min(self.Width / 1280, self.Height / 960)
    local width = Button.ResizeFloating(self.MusicButton, math.max(1, math.round(28 * scale)), scale)

    self.MusicButton.Root.Position = LayoutVector.new(0.5, math.round(-width / 2), 0.79, math.round(-32 * scale))
end

function TitleScreen:Update(dt)
    if not self.Root.Visible then
        return
    end

    self:Resize()
    self.Intro:Update()
    self.Credits:Update()
    self.NewGameIntro:Update()

    if self.MusicEnabled and not self.Credits.Playing and not self.StartingGame then
        self.MusicRetry -= dt

        if self.MusicRetry <= 0 and not Menu.IsMusicPlaying() then
            Menu.PlayMusic(music)
            self.MusicRetry = 5
        end
    end

    if self.Overlay.Visible and self.Fade < 3 then
        self.Fade = math.min(self.Fade + dt, 3)
        self.Transition.Opacity = 1 - self.Fade / 3
    end
end

function TitleScreen:OnInput(key)
    if not self.Root.Visible or not self.Overlay.Visible then
        return
    end

    if self.ExitDialog and self.ExitDialog.Root.Visible then
        self.ExitDialog:OnInput(key)
    elseif self.MusicButton.Root.Visible then
        if key == 'Escape' or key == 'b' or key == 'start' then
            Theme.PlaySound(Theme.Sounds.Cancel)
            self:ShowOptions(false)
        end
    else
        self.Actions:Navigate(key)
    end
end

function TitleScreen:Mount()
    self.Root.Parent = UI.Root
    self.Capture = Services.UIService:CaptureInput(self.Root, {CursorMode = Numidium.Enum.CursorMode.Free})
    Input.KeyDown:Connect(function(event) self:OnInput(event.ScanCodeName) end, self.Root)
    Input.GamepadButtonDown:Connect(function(event) self:OnInput(event.ButtonName) end, self.Root)
    Services.RunService.PreRender:Connect(function(dt) self:Update(dt) end)

    self.Intro:Play()
end

return table.freeze(TitleScreen)
