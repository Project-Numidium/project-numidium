local UI = OpenMW.UI
local Colors = OpenMW.Colors
local MenuService = OpenMW.Services.MenuService
local UserInputService = OpenMW.Services.UserInputService
local ContentService = OpenMW.Services.ContentService
local L10NService = OpenMW.Services.L10NService
local VFSService = OpenMW.Services.VFSService
local Button = require('scripts.omw-v2.ui.components.button')
local TextButton = require('scripts.omw-v2.ui.components.text_button')
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.omw-v2.ui.layout')
local Enum = OpenMW.Enum
local Alignment = Enum.Alignment
local HasMorrowind = ContentService.HasFile('Morrowind.esm')
local Artwork = 'textures/menu_morrowind.dds'
local HasArtwork = HasMorrowind and VFSService.FileExists(Artwork)
local AnimatedBackground = 'video/menu_background.bik'
local MultiplayerColors = {
    Pressed = Colors:FromHex('#e2ae59'),
    Highlighted = Colors:FromHex('#ffe59b'),
    Normal = Colors:FromHex('#f8db74'),
    Shadow = Colors:FromHex('#241306'),
}
local ButtonTextures = {
    NewGame = {
        Normal = 'textures/menu_newgame.dds',
        Hover = 'textures/menu_newgame_over.dds',
        Pressed = 'textures/menu_newgame_pressed.dds',
    },
    LoadGame = {
        Normal = 'textures/menu_loadgame.dds',
        Hover = 'textures/menu_loadgame_over.dds',
        Pressed = 'textures/menu_loadgame_pressed.dds',
    },
    Options = {
        Normal = 'textures/menu_options.dds',
        Hover = 'textures/menu_options_over.dds',
        Pressed = 'textures/menu_options_pressed.dds',
    },
    Credits = {
        Normal = 'textures/menu_credits.dds',
        Hover = 'textures/menu_credits_over.dds',
        Pressed = 'textures/menu_credits_pressed.dds',
    },
    Exit = {
        Normal = 'textures/menu_exitgame.dds',
        Hover = 'textures/menu_exitgame_over.dds',
        Pressed = 'textures/menu_exitgame_pressed.dds',
    },
}

local Root = UI.Frame.new()
local Backdrop = UI.ImageLabel.new()
local Background = UI.ImageLabel.new()
local Video = UI.VideoFrame.new()
local Actions = UI.Flex.new()
local function UpdateTextOpacity(Control)
    Control.Label.Opacity = if not Control.Root.Enabled then 0.5
        elseif Control.Pressed then 0.75
        elseif Control.Hovered or Control.Focused then 1
        else 0.9
end

local Skip = TextButton.new()
Skip.StateChanged:Connect(UpdateTextOpacity)
UpdateTextOpacity(Skip)
local SkipWidth, SkipHeight = 160, 32
local Fill = LayoutVector.new(1, 0, 1, 0)
Root.Size = Fill
Backdrop.Source = 'black'
Backdrop.Size = Fill
Backdrop.Parent = Root
Video.Size = Fill
local Version = UI.TextLabel.new()
Background.Source = HasArtwork and Artwork or ''
Background.Visible = false
local Art = Layout.Cell(Root)
Art.ZIndex = 1
Background.GridAlignSelf, Background.GridJustifySelf = Alignment.Center, Alignment.Center
Background.Parent = Art
Video.ZIndex = 2
Video.Parent = Root
local ActionArea = Layout.Cell(Root, UI.Insets.new(0, 0, 0, 24))
ActionArea.ZIndex = 3
Actions.FlexDirection = Enum.FlexDirection.Column
Actions.FitHeightToContent = true
Actions.GridAlignSelf, Actions.GridJustifySelf = Alignment.End, Alignment.Center
Actions.Parent = ActionArea
local SkipArea = Layout.Cell(Root, UI.Insets.new(0, 0, 24, 24))
SkipArea.ZIndex = 4
Skip.Root.Size = LayoutVector.new(0, SkipWidth, 0, SkipHeight)
Skip.Root.GridAlignSelf, Skip.Root.GridJustifySelf = Alignment.End, Alignment.End
Skip.Root.Visible = false
Skip.Root.Parent = SkipArea
Version.Text = MenuService.GetVersion()
Version.TextAlignH = OpenMW.Enum.Alignment.End
local VersionHeight = 40
local VersionArea = Layout.Cell(Root, UI.Insets.new(0, 0, 28, 9))
VersionArea.ZIndex = 3
Version.GridAlignSelf, Version.GridJustifySelf = Alignment.End, Alignment.End
Version.Parent = VersionArea

local ButtonHeight, RowHeight = 64, 48
local AfterVideo
local NewGameButton, LoadButton
local OptionsWindow
local LoadWindow
local StartingGame = false
local function CreateButtonRow()
    local Row = Layout.Cell(Actions)
    Row.Size = LayoutVector.new(1, 0, 0, RowHeight)
    Row.FlexShrink = 0
    return Row
end

local function UpdateTitleImage(Control)
    local Highlighted = Control.Hovered or Control.Focused
    Control.Image.Source = if Control.Root.Enabled and Control.Pressed then Control.PressedTexture
        elseif Control.Root.Enabled and Highlighted then Control.HoverTexture else Control.NormalTexture
end

local function CreateTitleButton(Label, Textures)
    local Row = CreateButtonRow()
    if not HasMorrowind or not VFSService.FileExists(Textures.Normal) then
        local Control = TextButton.new()
        Control.Label.Text = Label
        Control.Root.Size = LayoutVector.new(1, 0, 0, 36)
        Control.Root.GridAlignSelf = Alignment.Start
        Control.Root.Parent = Row
        Control.StateChanged:Connect(UpdateTextOpacity)
        UpdateTextOpacity(Control)
        return Control, Row
    end

    local Control = Button.new()
    Control.NormalTexture = Textures.Normal
    Control.HoverTexture = if VFSService.FileExists(Textures.Hover) then Textures.Hover else Textures.Normal
    Control.PressedTexture = if VFSService.FileExists(Textures.Pressed) then Textures.Pressed else Control.HoverTexture

    -- Clip the stock artwork's bottom padding without shrinking the lettering.
    local Width, Height = UI.GetImageSize(Textures.Normal)
    local ScaledWidth = math.floor(Width * ButtonHeight / math.max(1, Height))
    Control.Root.Size = LayoutVector.new(0, ScaledWidth, 0, RowHeight)
    Control.Root.GridJustifySelf = Alignment.Center
    Control.Root.Parent = Row
    Control.Image = UI.ImageLabel.new()
    Control.Image.Size = LayoutVector.new(1, 0, 0, ButtonHeight)
    Control.Image.Parent = Control.Root
    Control.StateChanged:Connect(UpdateTitleImage)
    UpdateTitleImage(Control)
    return Control, Row
end

local function UpdateMultiplayerAppearance(Control)
    Control.Label.TextColor = if Control.Pressed then MultiplayerColors.Pressed
        elseif Control.Hovered or Control.Focused then MultiplayerColors.Highlighted else MultiplayerColors.Normal
    Control.Label.Opacity = if Control.Root.Enabled then 1 else 0.5
end

local function PlayForeground(Path, Callback)
    if Path == '' or not VFSService.FileExists(Path) then
        Callback()
        return
    end
    AfterVideo = Callback
    Actions.Visible = false
    Skip.Root.Visible = true
    Skip.Root:Focus()
    Video.Looped = false
    Video.Source = Path
end

local function ShowTitle()
    Actions.Visible = true
    Skip.Root.Visible = false
    local Selected = MenuService.HasSaves() and LoadButton.Root or NewGameButton.Root
    Selected:Focus()
    Video.Looped = true
    Video.Source = VFSService.FileExists(AnimatedBackground) and AnimatedBackground or ''
end

local function FinishVideo()
    local Callback = AfterVideo
    AfterVideo = nil
    if Callback then
        Skip.Root.Visible = false
        Video.Source = ''
        Callback()
    end
end

local function PlayConfiguredVideo(Key, StockPath, Callback)
    local Name = MenuService.GetFallback(Key)
    local Configured = 'video/' .. Name
    PlayForeground(Name ~= '' and VFSService.FileExists(Configured) and Configured or StockPath, Callback)
end

local LocalizeMenu = L10NService.GetContext('LuaV2Title')
Skip.Label.Text = LocalizeMenu('Skip')
Skip.Activated:Connect(FinishVideo)
NewGameButton = CreateTitleButton(LocalizeMenu('NewGame'), ButtonTextures.NewGame)
NewGameButton.Activated:Connect(function()
    MenuService.StopMusic()
    PlayConfiguredVideo('Movies_New_Game', HasMorrowind and 'video/mw_intro.bik' or '', function()
        StartingGame = true
        ShowTitle()
        MenuService.NewGame()
    end)
end)

local LoadRow
LoadButton, LoadRow = CreateTitleButton(LocalizeMenu('LoadGame'), ButtonTextures.LoadGame)
LoadButton.Activated:Connect(function()
    LoadWindow = require('scripts.omw-v2.ui.load_game.dialog').new()
    LoadWindow.Root.Parent = Root
    LoadWindow.Closed:Connect(function(RestoreFocus)
        LoadWindow = nil
        Actions.Visible = true
        if RestoreFocus then
            local Selected = if MenuService.HasSaves() then LoadButton.Root else NewGameButton.Root
            Selected:Focus()
        end
    end)
    Actions.Visible = false
    LoadWindow.Open()
end)

local MultiplayerButton = TextButton.new()
local Multiplayer = MultiplayerButton.Root
local MultiplayerLabel = MultiplayerButton.Label
MultiplayerLabel.Text = LocalizeMenu('Multiplayer')
Multiplayer.Size = LayoutVector.new(1, 0, 0, 36)
Multiplayer.GridAlignSelf = Alignment.Start
Multiplayer.Parent = CreateButtonRow()
local UpdateMultiplayer = if HasMorrowind then UpdateMultiplayerAppearance else UpdateTextOpacity
MultiplayerButton.StateChanged:Connect(UpdateMultiplayer)
UpdateMultiplayer(MultiplayerButton)
if HasMorrowind then
    Multiplayer.Size = LayoutVector.new(1, 0, 0, RowHeight)
    MultiplayerLabel.TextSize = 29
    local Shadow = UI.TextLabel.new()
    Shadow.Text = MultiplayerLabel.Text
    Shadow.Font = MultiplayerLabel.Font
    Shadow.TextSize = MultiplayerLabel.TextSize
    Shadow.TextAlignH, Shadow.TextAlignV = MultiplayerLabel.TextAlignH, MultiplayerLabel.TextAlignV
    Shadow.TextColor = MultiplayerColors.Shadow
    Shadow.Opacity = 0.4
    local ShadowLayer = UI.Frame.new()
    ShadowLayer.Size = Fill
    ShadowLayer.Padding = UI.Insets.new(1, 1, 0, 0)
    ShadowLayer.Parent = Multiplayer
    Shadow.Size = LayoutVector.new(1, 1, 1, 1)
    Shadow.Parent = ShadowLayer
    MultiplayerLabel.ZIndex = 1
end

local OptionsButton = CreateTitleButton(LocalizeMenu('Options'), ButtonTextures.Options)
OptionsButton.Activated:Connect(function()
    if not OptionsWindow then
        OptionsWindow = require('scripts.omw-v2.ui.options.settings_shell').new()
        OptionsWindow.Root.Parent = Root
        OptionsWindow.Closed:Connect(function(RestoreFocus)
            Actions.Visible = true
            if RestoreFocus then
                NewGameButton.Root:Focus()
            end
        end)
    end
    Actions.Visible = false
    OptionsWindow.Open()
end)

local Credits = 'video/mw_credits.bik'
local TitleMusic = 'music/special/morrowind title.mp3'
local function PlayTheme()
    if HasMorrowind and VFSService.FileExists(TitleMusic) then
        MenuService.PlayMusic(TitleMusic)
    end
end
if HasMorrowind and VFSService.FileExists(Credits) then
    local CreditsButton = CreateTitleButton(LocalizeMenu('Credits'), ButtonTextures.Credits)
    CreditsButton.Activated:Connect(function()
        MenuService.StopMusic()
        PlayForeground(Credits, function()
            PlayTheme()
            ShowTitle()
        end)
    end)
end
local ExitButton = CreateTitleButton(LocalizeMenu('Exit'), ButtonTextures.Exit)
ExitButton.Activated:Connect(function() MenuService.Quit() end)

Root.Parent = UI.Root
if not MenuService.ClaimTitle() then
    Root:Destroy()
    return
end

local Started = false
local LastWidth, LastHeight
local function UpdateTitle()
    if not Started then
        Started = true
        PlayTheme()
        if HasMorrowind then
            PlayConfiguredVideo('Movies_Morrowind_Logo', 'video/mw_logo.bik', ShowTitle)
        else
            PlayConfiguredVideo('Movies_Game_Logo', '', ShowTitle)
        end
    elseif AfterVideo and (Video.PlaybackState == 'Ended' or Video.PlaybackState == 'Failed') then
        FinishVideo()
    elseif not StartingGame and not AfterVideo and not MenuService.IsMusicPlaying() then
        PlayTheme()
    end

    local Width, Height = UI.GetViewportSize()
    local Playback = Video.PlaybackState
    local ShowArtwork = HasArtwork and not AfterVideo
        and (Playback == 'Stopped' or Playback == 'Failed' or Playback == 'Ended')
    if Background.Visible ~= ShowArtwork then
        Background.Visible = ShowArtwork
    end
    local ShowVersion = AfterVideo == nil and not LoadWindow and not (OptionsWindow and OptionsWindow.IsOpen())
    if Version.Visible ~= ShowVersion then
        Version.Visible = ShowVersion
    end
    LoadRow.Visible = MenuService.HasSaves()
    if Width == LastWidth and Height == LastHeight then
        return
    end
    LastWidth, LastHeight = Width, Height
    Actions.Size = LayoutVector.new(0, math.min(Width, 300), 0, 0)
    if HasArtwork then
        local X = math.max(0, math.floor((Width - Height * 4 / 3) / 2))
        local Y = math.max(0, math.floor((Height - Width * 3 / 4) / 2))
        Background.Size = LayoutVector.new(0, Width - 2 * X, 0, Height - 2 * Y)
    end
    local VersionWidth = math.min(math.max(0, Width - 28), 280)
    Version.Size = LayoutVector.new(0, VersionWidth, 0, VersionHeight)
end

local FrameConnection
FrameConnection = OpenMW.Events.OnFrame:Connect(function()
    if not MenuService.IsTitleVisible() then
        return
    end
    local Success, Message = pcall(UpdateTitle)
    if not Success then
        FrameConnection:Disconnect()
        Root:Destroy()
        MenuService.ReleaseTitle()
        error(Message)
    end
end)

OpenMW.Events.OnStateChanged:Connect(function()
    StartingGame = false
    if LoadWindow and not MenuService.IsTitleVisible() then LoadWindow.Close(false) end
end)

local function CloseActiveDialog()
    if LoadWindow then
        LoadWindow.Back()
        return true
    end
    if OptionsWindow and OptionsWindow.IsOpen() then
        OptionsWindow.Back()
        return true
    end
    return false
end

UserInputService.KeyDown:Connect(function(Event)
    if Event.ScanCodeName == 'Escape' and MenuService.IsTitleVisible() and not CloseActiveDialog() then
        FinishVideo()
    end
end)

UserInputService.GamepadButtonDown:Connect(function(Event)
    if not MenuService.IsTitleVisible() then return end
    if Event.ButtonName == 'b' or Event.ButtonName == 'start' then
        CloseActiveDialog()
    elseif Event.ButtonName == 'y' and LoadWindow then
        LoadWindow.OpenCharacterPicker()
    end
end)
