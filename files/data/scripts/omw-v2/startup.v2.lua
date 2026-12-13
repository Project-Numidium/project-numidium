local ui = OpenMW.UI
local colors = OpenMW.Colors
local menu = OpenMW.Services.MenuService
local input = OpenMW.Services.UserInputService
local content = OpenMW.Services.ContentService
local l10n = OpenMW.Services.L10NService
local vfs = OpenMW.Services.VFSService
local buttons = require('scripts.omw-v2.ui.button')
local layout = ui.LayoutVector.new
local flow = require('scripts.omw-v2.ui.layout')
local enum = OpenMW.Enum
local alignment = enum.Alignment
local fraction = ui.GridTrack.Fraction
local morrowind = content.HasFile('Morrowind.esm')
local artwork = 'textures/menu_morrowind.dds'
local hasArtwork = morrowind and vfs.FileExists(artwork)
local animatedBackground = 'video/menu_background.bik'
local multiplayerColors = {
    Pressed = colors:FromHex('#e2ae59'),
    Highlighted = colors:FromHex('#ffe59b'),
    Normal = colors:FromHex('#f8db74'),
    Shadow = colors:FromHex('#241306'),
}
local buttonTextures = {
    NewGame = {
        normal = 'textures/menu_newgame.dds',
        hover = 'textures/menu_newgame_over.dds',
        pressed = 'textures/menu_newgame_pressed.dds',
    },
    LoadGame = {
        normal = 'textures/menu_loadgame.dds',
        hover = 'textures/menu_loadgame_over.dds',
        pressed = 'textures/menu_loadgame_pressed.dds',
    },
    Options = {
        normal = 'textures/menu_options.dds',
        hover = 'textures/menu_options_over.dds',
        pressed = 'textures/menu_options_pressed.dds',
    },
    Credits = {
        normal = 'textures/menu_credits.dds',
        hover = 'textures/menu_credits_over.dds',
        pressed = 'textures/menu_credits_pressed.dds',
    },
    Exit = {
        normal = 'textures/menu_exitgame.dds',
        hover = 'textures/menu_exitgame_over.dds',
        pressed = 'textures/menu_exitgame_pressed.dds',
    },
}

local root = ui.Frame.new()
local backdrop = ui.ImageLabel.new()
local background = ui.ImageLabel.new()
local video = ui.VideoFrame.new()
local actions = ui.Flex.new()
local skip = buttons.text()
local skipWidth, skipHeight = 160, 32
local fill = layout(1, 0, 1, 0)
root.Size = fill
backdrop.Source = 'black'
backdrop.Size = fill
backdrop.Parent = root
video.Size = fill
local version = ui.TextLabel.new()
background.Source = hasArtwork and artwork or ''
background.Visible = false
local art = flow.Grid(root, {fraction(1)}, {fraction(1)})
art.ZIndex = 1
background.GridAlignSelf, background.GridJustifySelf = alignment.Center, alignment.Center
background.Parent = art
video.ZIndex = 2
video.Parent = root
local actionArea = flow.Grid(root, {fraction(1)}, {fraction(1)}, ui.Insets.new(0, 0, 0, 24))
actionArea.ZIndex = 3
actions.FlexDirection = enum.FlexDirection.Column
actions.FitHeightToContent = true
actions.GridAlignSelf, actions.GridJustifySelf = alignment.End, alignment.Center
actions.Parent = actionArea
local skipArea = flow.Grid(root, {fraction(1)}, {fraction(1)}, ui.Insets.new(0, 0, 24, 24))
skipArea.ZIndex = 4
skip.Root.Size = layout(0, skipWidth, 0, skipHeight)
skip.Root.GridAlignSelf, skip.Root.GridJustifySelf = alignment.End, alignment.End
skip.Root.Visible = false
skip.Root.Parent = skipArea
version.Text = menu.GetVersion()
version.TextAlignH = OpenMW.Enum.Alignment.End
local versionHeight = 40
local versionArea = flow.Grid(root, {fraction(1)}, {fraction(1)}, ui.Insets.new(0, 0, 28, 9))
versionArea.ZIndex = 3
version.GridAlignSelf, version.GridJustifySelf = alignment.End, alignment.End
version.Parent = versionArea

local buttonHeight, rowHeight = 64, 48
local afterVideo
local primary, load, loadRow
local optionsWindow
local loadWindow
local startingGame = false
local function button(label, textures, callback, updateAppearance)
    local row = flow.Grid(actions, {fraction(1)}, {fraction(1)})
    row.Size = layout(1, 0, 0, rowHeight)
    row.FlexShrink = 0
    local item
    if morrowind and textures and vfs.FileExists(textures.normal) then
        local normal = textures.normal
        local hover = textures.hover
        local pressed = textures.pressed
        if not vfs.FileExists(hover) then hover = normal end
        if not vfs.FileExists(pressed) then pressed = hover end
        local image = ui.ImageLabel.new()
        item = buttons.new(function(enabled, _, highlighted, pushing)
            image.Source = if enabled and pushing then pressed elseif enabled and highlighted then hover else normal
        end)
        -- The row clips the stock texture's bottom padding without shrinking the lettering.
        local width, height = ui.GetImageSize(normal)
        local scaledWidth = math.floor(width * buttonHeight / math.max(1, height))
        item.Root.Size = layout(0, scaledWidth, 0, rowHeight)
        item.Root.GridJustifySelf = alignment.Center
        image.Size = layout(1, 0, 0, buttonHeight)
        image.Parent = item.Root
    else
        item = buttons.text(updateAppearance)
        item.Label.Text = label
        item.Root.Size = layout(1, 0, 0, 36)
        item.Root.GridAlignSelf = alignment.Start
    end
    item.Root.Parent = row
    if callback then
        item.Activated:Connect(function() callback() end)
    end
    return item.Root, row, item.Label
end

local function updateMultiplayerAppearance(label, enabled, _, highlighted, pressed)
    label.TextColor = if pressed then multiplayerColors.Pressed
        elseif highlighted then multiplayerColors.Highlighted else multiplayerColors.Normal
    label.Opacity = if enabled then 1 else 0.5
end

local function playForeground(path, callback)
    if path == '' or not vfs.FileExists(path) then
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

local function showTitle()
    actions.Visible = true
    skip.Root.Visible = false
    local selected = menu.HasSaves() and load or primary
    selected:Focus()
    video.Looped = true
    video.Source = vfs.FileExists(animatedBackground) and animatedBackground or ''
end

local function finishVideo()
    local callback = afterVideo
    afterVideo = nil
    if callback then
        skip.Root.Visible = false
        video.Source = ''
        callback()
    end
end

local function playConfiguredVideo(key, stockPath, callback)
    local name = menu.GetFallback(key)
    local configured = 'video/' .. name
    playForeground(name ~= '' and vfs.FileExists(configured) and configured or stockPath, callback)
end

local text = l10n.GetContext('LuaV2Title')
skip.Label.Text = text('Skip')
skip.Activated:Connect(finishVideo)
primary = button(text('NewGame'), buttonTextures.NewGame, function()
    menu.StopMusic()
    playConfiguredVideo('Movies_New_Game', morrowind and 'video/mw_intro.bik' or '', function()
        startingGame = true
        showTitle()
        menu.NewGame()
    end)
end)
load, loadRow = button(text('LoadGame'), buttonTextures.LoadGame, function()
    loadWindow = require('scripts.omw-v2.ui.load_game.dialog').new(root, function(restoreFocus)
        loadWindow = nil
        actions.Visible = true
        if restoreFocus then
            local selected = if menu.HasSaves() then load else primary
            selected:Focus()
        end
    end)
    actions.Visible = false
end)
local multiplayer, _, multiplayerLabel = button(text('Multiplayer'), nil, nil, morrowind and updateMultiplayerAppearance or nil)
if morrowind then
    multiplayer.Size = layout(1, 0, 0, rowHeight)
    multiplayerLabel.TextSize = 29
    local shadow = ui.TextLabel.new()
    shadow.Text = multiplayerLabel.Text
    shadow.Font = multiplayerLabel.Font
    shadow.TextSize = multiplayerLabel.TextSize
    shadow.TextAlignH, shadow.TextAlignV = multiplayerLabel.TextAlignH, multiplayerLabel.TextAlignV
    shadow.TextColor = multiplayerColors.Shadow
    shadow.Opacity = 0.4
    local shadowLayer = ui.Frame.new()
    shadowLayer.Size = fill
    shadowLayer.Padding = ui.Insets.new(1, 1, 0, 0)
    shadowLayer.Parent = multiplayer
    shadow.Size = layout(1, 1, 1, 1)
    shadow.Parent = shadowLayer
    multiplayerLabel.ZIndex = 1
end
button(text('Options'), buttonTextures.Options, function()
    if not optionsWindow then
        optionsWindow = require('scripts.omw-v2.ui.options.settings_shell').new(root, function(restoreFocus)
            actions.Visible = true
            if restoreFocus then
                primary:Focus()
            end
        end)
    end
    actions.Visible = false
    optionsWindow.Open()
end)
local credits = 'video/mw_credits.bik'
local theme = 'music/special/morrowind title.mp3'
local function playTheme()
    if morrowind and vfs.FileExists(theme) then
        menu.PlayMusic(theme)
    end
end
if morrowind and vfs.FileExists(credits) then
    button(text('Credits'), buttonTextures.Credits, function()
        menu.StopMusic()
        playForeground(credits, function()
            playTheme()
            showTitle()
        end)
    end)
end
button(text('Exit'), buttonTextures.Exit, menu.Quit)

root.Parent = ui.Root
if not menu.ClaimTitle() then
    root:Destroy()
    return
end

local started = false
local lastWidth, lastHeight
local function update()
    if not started then
        started = true
        playTheme()
        if morrowind then
            playConfiguredVideo('Movies_Morrowind_Logo', 'video/mw_logo.bik', showTitle)
        else
            playConfiguredVideo('Movies_Game_Logo', '', showTitle)
        end
    elseif afterVideo and (video.PlaybackState == 'Ended' or video.PlaybackState == 'Failed') then
        finishVideo()
    elseif not startingGame and not afterVideo and not menu.IsMusicPlaying() then
        playTheme()
    end

    local width, height = ui.GetViewportSize()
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
    loadRow.Visible = menu.HasSaves()
    if width == lastWidth and height == lastHeight then
        return
    end
    lastWidth, lastHeight = width, height
    actions.Size = layout(0, math.min(width, 300), 0, 0)
    if hasArtwork then
        local x = math.max(0, math.floor((width - height * 4 / 3) / 2))
        local y = math.max(0, math.floor((height - width * 3 / 4) / 2))
        background.Size = layout(0, width - 2 * x, 0, height - 2 * y)
    end
    local versionWidth = math.min(math.max(0, width - 28), 280)
    version.Size = layout(0, versionWidth, 0, versionHeight)
end

local render
render = OpenMW.Events.OnFrame:Connect(function()
    if not menu.IsTitleVisible() then
        return
    end
    local ok, message = pcall(update)
    if not ok then
        render:Disconnect()
        root:Destroy()
        menu.ReleaseTitle()
        error(message)
    end
end)

OpenMW.Events.OnStateChanged:Connect(function()
    startingGame = false
    if loadWindow and not menu.IsTitleVisible() then loadWindow.Close(false) end
end)

local function closeDialog()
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

input.KeyDown:Connect(function(event)
    if event.ScanCodeName == 'Escape' and menu.IsTitleVisible() and not closeDialog() then
        finishVideo()
    end
end)

input.GamepadButtonDown:Connect(function(event)
    if not menu.IsTitleVisible() then return end
    if event.ButtonName == 'b' or event.ButtonName == 'start' then
        closeDialog()
    elseif event.ButtonName == 'y' and loadWindow then
        loadWindow.OpenCharacterPicker()
    end
end)
