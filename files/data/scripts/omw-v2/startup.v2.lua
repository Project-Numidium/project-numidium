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
local hasMorrowind = ContentService.HasFile('Morrowind.esm')
local artwork = 'textures/menu_morrowind.dds'
local hasArtwork = hasMorrowind and VFSService.FileExists(artwork)
local animatedBackground = 'video/menu_background.bik'
local multiplayerColors = {
    Pressed = Colors:FromHex('#e2ae59'),
    Highlighted = Colors:FromHex('#ffe59b'),
    Normal = Colors:FromHex('#f8db74'),
    Shadow = Colors:FromHex('#241306'),
}
local buttonTextures = {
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

local root = UI.Frame.new()
local backdrop = UI.ImageLabel.new()
local background = UI.ImageLabel.new()
local video = UI.VideoFrame.new()
local actions = UI.Flex.new()

local function UpdateTextOpacity(control)
    control.Label.Opacity = if not control.Root.Enabled then 0.5
        elseif control.Pressed then 0.75
        elseif control.Hovered or control.Focused then 1
        else 0.9
end

local skip = TextButton.new()

skip.StateChanged:Connect(UpdateTextOpacity)
UpdateTextOpacity(skip)

local skipWidth, skipHeight = 160, 32
local fill = LayoutVector.new(1, 0, 1, 0)
root.Size = fill

backdrop.Source = 'black'
backdrop.Size = fill
backdrop.Parent = root

video.Size = fill

local version = UI.TextLabel.new()

background.Source = hasArtwork and artwork or ''
background.Visible = false

local art = Layout.Cell(root)
art.ZIndex = 1

background.GridAlignSelf, background.GridJustifySelf = Alignment.Center, Alignment.Center
background.Parent = art

video.ZIndex = 2
video.Parent = root

local actionArea = Layout.Cell(root, UI.Insets.new(0, 0, 0, 24))
actionArea.ZIndex = 3

actions.FlexDirection = Enum.FlexDirection.Column
actions.FitHeightToContent = true
actions.GridAlignSelf, actions.GridJustifySelf = Alignment.End, Alignment.Center
actions.Parent = actionArea

local skipArea = Layout.Cell(root, UI.Insets.new(0, 0, 24, 24))
skipArea.ZIndex = 4

skip.Root.Size = LayoutVector.new(0, skipWidth, 0, skipHeight)
skip.Root.GridAlignSelf, skip.Root.GridJustifySelf = Alignment.End, Alignment.End
skip.Root.Visible = false
skip.Root.Parent = skipArea

version.Text = MenuService.GetVersion()
version.TextAlignH = OpenMW.Enum.Alignment.End

local versionHeight = 40

local versionArea = Layout.Cell(root, UI.Insets.new(0, 0, 28, 9))
versionArea.ZIndex = 3

version.GridAlignSelf, version.GridJustifySelf = Alignment.End, Alignment.End
version.Parent = versionArea

local buttonHeight, rowHeight = 64, 48
local afterVideo
local newGameButton, loadButton
local optionsWindow
local loadWindow
local startingGame = false

local function CreateButtonRow()
    local row = Layout.Cell(actions)
    row.Size = LayoutVector.new(1, 0, 0, rowHeight)
    row.FlexShrink = 0

    return row
end

local function UpdateTitleImage(control)
    local highlighted = control.Hovered or control.Focused

    control.Image.Source = if control.Root.Enabled and control.Pressed then control.PressedTexture
        elseif control.Root.Enabled and highlighted then control.HoverTexture
        else control.NormalTexture
end

local function CreateTitleButton(label, textures)
    local row = CreateButtonRow()

    if not hasMorrowind or not VFSService.FileExists(textures.Normal) then
        local control = TextButton.new()
        control.Label.Text = label
        control.Root.Size = LayoutVector.new(1, 0, 0, 36)
        control.Root.GridAlignSelf = Alignment.Start
        control.Root.Parent = row

        control.StateChanged:Connect(UpdateTextOpacity)
        UpdateTextOpacity(control)

        return control, row
    end

    local control = Button.new()
    control.NormalTexture = textures.Normal
    control.HoverTexture = if VFSService.FileExists(textures.Hover) then textures.Hover else textures.Normal
    control.PressedTexture = if VFSService.FileExists(textures.Pressed) then textures.Pressed else control.HoverTexture

    -- Clip the stock artwork's bottom padding without shrinking the lettering.
    local width, height = UI.GetImageSize(textures.Normal)
    local scaledWidth = math.floor(width * buttonHeight / math.max(1, height))

    control.Root.Size = LayoutVector.new(0, scaledWidth, 0, rowHeight)
    control.Root.GridJustifySelf = Alignment.Center
    control.Root.Parent = row
    control.Image = UI.ImageLabel.new()
    control.Image.Size = LayoutVector.new(1, 0, 0, buttonHeight)
    control.Image.Parent = control.Root

    control.StateChanged:Connect(UpdateTitleImage)
    UpdateTitleImage(control)

    return control, row
end

local function UpdateMultiplayerAppearance(control)
    control.Label.TextColor = if control.Pressed then multiplayerColors.Pressed
        elseif control.Hovered or control.Focused then multiplayerColors.Highlighted
        else multiplayerColors.Normal
    control.Label.Opacity = if control.Root.Enabled then 1 else 0.5
end

local function PlayForeground(path, callback)
    if path == '' or not VFSService.FileExists(path) then
        callback()
        return
    end

    afterVideo = callback
    actions.Visible = false
    skip.Root.Visible = true

    skip.Root:Focus()

    video.Looped = false
    video.Source = path
end

local function ShowTitle()
    actions.Visible = true
    skip.Root.Visible = false

    local selected = MenuService.HasSaves() and loadButton.Root or newGameButton.Root

    selected:Focus()

    video.Looped = true
    video.Source = VFSService.FileExists(animatedBackground) and animatedBackground or ''
end

local function FinishVideo()
    local callback = afterVideo
    afterVideo = nil

    if callback then
        skip.Root.Visible = false
        video.Source = ''
        callback()
    end
end

local function PlayConfiguredVideo(key, stockPath, callback)
    local name = MenuService.GetFallback(key)
    local configured = 'video/' .. name
    PlayForeground(name ~= '' and VFSService.FileExists(configured) and configured or stockPath, callback)
end

local LocalizeMenu = L10NService.GetContext('LuaV2Title')
skip.Label.Text = LocalizeMenu('Skip')

skip.Activated:Connect(FinishVideo)

newGameButton = CreateTitleButton(LocalizeMenu('NewGame'), buttonTextures.NewGame)

newGameButton.Activated:Connect(function()
    MenuService.StopMusic()

    PlayConfiguredVideo('Movies_New_Game', hasMorrowind and 'video/mw_intro.bik' or '', function()
        startingGame = true
        ShowTitle()
        MenuService.NewGame()
    end)
end)

local loadRow
loadButton, loadRow = CreateTitleButton(LocalizeMenu('LoadGame'), buttonTextures.LoadGame)

loadButton.Activated:Connect(function()
    loadWindow = require('scripts.omw-v2.ui.load_game.dialog').new()
    loadWindow.Root.Parent = root

    loadWindow.Closed:Connect(function(restoreFocus)
        loadWindow = nil
        actions.Visible = true

        if restoreFocus then
            local selected = if MenuService.HasSaves() then loadButton.Root else newGameButton.Root

            selected:Focus()
        end
    end)

    actions.Visible = false
    loadWindow.Open()
end)

local multiplayerButton = TextButton.new()
local multiplayer = multiplayerButton.Root
local multiplayerLabel = multiplayerButton.Label
multiplayerLabel.Text = LocalizeMenu('Multiplayer')

multiplayer.Size = LayoutVector.new(1, 0, 0, 36)
multiplayer.GridAlignSelf = Alignment.Start
multiplayer.Parent = CreateButtonRow()

local updateMultiplayer = if hasMorrowind then UpdateMultiplayerAppearance else UpdateTextOpacity

multiplayerButton.StateChanged:Connect(updateMultiplayer)
updateMultiplayer(multiplayerButton)

if hasMorrowind then
    multiplayer.Size = LayoutVector.new(1, 0, 0, rowHeight)
    multiplayerLabel.TextSize = 29

    local shadow = UI.TextLabel.new()
    shadow.Text = multiplayerLabel.Text
    shadow.Font = multiplayerLabel.Font
    shadow.TextSize = multiplayerLabel.TextSize
    shadow.TextAlignH, shadow.TextAlignV = multiplayerLabel.TextAlignH, multiplayerLabel.TextAlignV
    shadow.TextColor = multiplayerColors.Shadow
    shadow.Opacity = 0.4

    local shadowLayer = UI.Frame.new()
    shadowLayer.Size = fill
    shadowLayer.Padding = UI.Insets.new(1, 1, 0, 0)
    shadowLayer.Parent = multiplayer

    shadow.Size = LayoutVector.new(1, 1, 1, 1)
    shadow.Parent = shadowLayer

    multiplayerLabel.ZIndex = 1
end

local optionsButton = CreateTitleButton(LocalizeMenu('Options'), buttonTextures.Options)

optionsButton.Activated:Connect(function()
    if not optionsWindow then
        optionsWindow = require('scripts.omw-v2.ui.options.settings_shell').new()
        optionsWindow.Root.Parent = root

        optionsWindow.Closed:Connect(function(restoreFocus)
            actions.Visible = true

            if restoreFocus then
                newGameButton.Root:Focus()
            end
        end)
    end

    actions.Visible = false
    optionsWindow.Open()
end)

local credits = 'video/mw_credits.bik'
local titleMusic = 'music/special/morrowind title.mp3'

local function PlayTheme()
    if hasMorrowind and VFSService.FileExists(titleMusic) then
        MenuService.PlayMusic(titleMusic)
    end
end

if hasMorrowind and VFSService.FileExists(credits) then
    local creditsButton = CreateTitleButton(LocalizeMenu('Credits'), buttonTextures.Credits)

    creditsButton.Activated:Connect(function()
        MenuService.StopMusic()

        PlayForeground(credits, function()
            PlayTheme()
            ShowTitle()
        end)
    end)
end

local exitButton = CreateTitleButton(LocalizeMenu('Exit'), buttonTextures.Exit)

exitButton.Activated:Connect(function() MenuService.Quit() end)

root.Parent = UI.Root

if not MenuService.ClaimTitle() then
    root:Destroy()
    return
end

local started = false
local lastWidth, lastHeight

local function UpdateTitle()
    if not started then
        started = true
        PlayTheme()

        if hasMorrowind then
            PlayConfiguredVideo('Movies_Morrowind_Logo', 'video/mw_logo.bik', ShowTitle)
        else
            PlayConfiguredVideo('Movies_Game_Logo', '', ShowTitle)
        end
    elseif afterVideo and (video.PlaybackState == 'Ended' or video.PlaybackState == 'Failed') then
        FinishVideo()
    elseif not startingGame and not afterVideo and not MenuService.IsMusicPlaying() then
        PlayTheme()
    end

    local width, height = UI.GetViewportSize()
    local playback = video.PlaybackState

    local showArtwork = hasArtwork and not afterVideo
        and (playback == 'Stopped' or playback == 'Failed' or playback == 'Ended')

    if background.Visible ~= showArtwork then
        background.Visible = showArtwork
    end

    local showVersion = afterVideo == nil and not loadWindow and not (optionsWindow and optionsWindow.IsOpen())

    if version.Visible ~= showVersion then
        version.Visible = showVersion
    end

    loadRow.Visible = MenuService.HasSaves()

    if width == lastWidth and height == lastHeight then
        return
    end

    lastWidth, lastHeight = width, height
    actions.Size = LayoutVector.new(0, math.min(width, 300), 0, 0)

    if hasArtwork then
        local x = math.max(0, math.floor((width - height * 4 / 3) / 2))
        local y = math.max(0, math.floor((height - width * 3 / 4) / 2))
        background.Size = LayoutVector.new(0, width - 2 * x, 0, height - 2 * y)
    end

    local versionWidth = math.min(math.max(0, width - 28), 280)
    version.Size = LayoutVector.new(0, versionWidth, 0, versionHeight)
end

local frameConnection
frameConnection = OpenMW.Events.OnFrame:Connect(function()
    if not MenuService.IsTitleVisible() then
        return
    end

    local success, message = pcall(UpdateTitle)

    if not success then
        frameConnection:Disconnect()
        root:Destroy()
        MenuService.ReleaseTitle()
        error(message)
    end
end)

OpenMW.Events.OnStateChanged:Connect(function()
    startingGame = false

    if loadWindow and not MenuService.IsTitleVisible() then
        loadWindow.Close(false)
    end
end)

local function CloseActiveDialog()
    if loadWindow then
        loadWindow.Back()
        return true
    end

    if optionsWindow and optionsWindow.IsOpen() then
        optionsWindow.Back()
        return true
    end

    return false
end

UserInputService.KeyDown:Connect(function(event)
    if event.ScanCodeName == 'Escape' and MenuService.IsTitleVisible() and not CloseActiveDialog() then
        FinishVideo()
    end
end)

UserInputService.GamepadButtonDown:Connect(function(event)
    if not MenuService.IsTitleVisible() then
        return
    end

    if event.ButtonName == 'b' or event.ButtonName == 'start' then
        CloseActiveDialog()
    elseif event.ButtonName == 'y' and loadWindow then
        loadWindow.OpenCharacterPicker()
    end
end)
