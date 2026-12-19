local UI = Numidium.UI
local Colors = Numidium.Colors
local Alignment = Numidium.Enum.Alignment
local LayoutVector = UI.LayoutVector
local VFSService = Numidium.Services.VFSService
local LocalizeMenu = Numidium.Services.L10NService.GetContext('LuaV2Title')
local Button = require('scripts.numidium-v2.ui.components.button')
local TextButton = require('scripts.numidium-v2.ui.components.text_button')

local buttonHeight, rowHeight = 64, 48
local goldColors = {
    Pressed = Colors:FromHex('#e2ae59'),
    Highlighted = Colors:FromHex('#ffe59b'),
    Normal = Colors:FromHex('#f8db74'),
    Shadow = Colors:FromHex('#241306'),
}
local buttonTextures = {
    ReturnGame = {
        Normal = 'textures/menu_return.dds',
        Hover = 'textures/menu_return_over.dds',
        Pressed = 'textures/menu_return_pressed.dds',
    },
    ReturnToTitle = {
        Normal = 'textures/menu_title.dds',
        Hover = 'textures/menu_title_over.dds',
        Pressed = 'textures/menu_title_pressed.dds',
    },
    SaveGame = {
        Normal = 'textures/menu_savegame.dds',
        Hover = 'textures/menu_savegame_over.dds',
        Pressed = 'textures/menu_savegame_pressed.dds',
    },
    Multiplayer = {
        Normal = 'textures/menu_multiplayer.dds',
        Hover = 'textures/menu_multiplayer_over.dds',
        Pressed = 'textures/menu_multiplayer_pressed.dds',
    },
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

local MenuButton = {}

function MenuButton.new(actions, key)
    local textures = buttonTextures[key]
    local label = LocalizeMenu(key)

    if not VFSService.FileExists(textures.Normal) then
        if key == 'Multiplayer' or key == 'ReturnToTitle' then
            return MenuButton.CreateGoldButton(actions, label)
        end

        return actions:CreateTextButton(label)
    end

    local row = actions:CreateButtonRow()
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

    control.StateChanged:Connect(MenuButton.UpdateTitleImage)
    MenuButton.UpdateTitleImage(control)

    return control, row
end

function MenuButton.CreateGoldButton(actions, label)
    local button = TextButton.new()
    button.Label.Text = label
    button.Root.Size = LayoutVector.new(1, 0, 0, rowHeight)
    button.Root.GridAlignSelf = Alignment.Start
    local row = actions:CreateButtonRow()
    button.Root.Parent = row
    button.Label.TextSize = 29
    button.Label.ZIndex = 1

    button.StateChanged:Connect(MenuButton.UpdateGoldButton)
    MenuButton.UpdateGoldButton(button)

    local shadow = UI.TextLabel.new()
    shadow.Text = button.Label.Text
    shadow.Font = button.Label.Font
    shadow.TextSize = button.Label.TextSize
    shadow.TextAlignH, shadow.TextAlignV = button.Label.TextAlignH, button.Label.TextAlignV
    shadow.TextColor = goldColors.Shadow
    shadow.Opacity = 0.4

    local shadowLayer = UI.Frame.new()
    shadowLayer.Size = LayoutVector.new(1, 0, 1, 0)
    shadowLayer.Padding = UI.Insets.new(1, 1, 0, 0)
    shadowLayer.Parent = button.Root

    shadow.Size = LayoutVector.new(1, 1, 1, 1)
    shadow.Parent = shadowLayer

    return button, row
end

function MenuButton.UpdateTitleImage(control)
    local highlighted = control.Hovered or control.Focused

    control.Image.Source = if control.Root.Enabled and control.Pressed then control.PressedTexture
        elseif control.Root.Enabled and highlighted then control.HoverTexture
        else control.NormalTexture
end

function MenuButton.UpdateGoldButton(control)
    control.Label.TextColor = if control.Pressed then goldColors.Pressed
        elseif control.Hovered or control.Focused then goldColors.Highlighted
        else goldColors.Normal
    control.Label.Opacity = if control.Root.Enabled then 1 else 0.5
end

return table.freeze(MenuButton)
