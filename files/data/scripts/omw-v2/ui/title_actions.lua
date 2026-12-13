local UI = OpenMW.UI
local Colors = OpenMW.Colors
local Alignment = OpenMW.Enum.Alignment
local LayoutVector = UI.LayoutVector
local VFSService = OpenMW.Services.VFSService
local LocalizeMenu = OpenMW.Services.L10NService.GetContext('LuaV2Title')
local Button = require('scripts.omw-v2.ui.components.button')
local TextButton = require('scripts.omw-v2.ui.components.text_button')
local Layout = require('scripts.omw-v2.ui.layout')

local buttonHeight, rowHeight = 64, 48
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

local TitleActions = {}
TitleActions.__index = TitleActions

function TitleActions.new(hasMorrowind, showCredits)
    local self = setmetatable({}, TitleActions)
    self.HasMorrowind = hasMorrowind

    self.Root = UI.Flex.new()
    self.Root.FlexDirection = OpenMW.Enum.FlexDirection.Column
    self.Root.FitHeightToContent = true
    self.Root.GridAlignSelf, self.Root.GridJustifySelf = Alignment.End, Alignment.Center

    self.NewGame = self:CreateTitleButton(LocalizeMenu('NewGame'), buttonTextures.NewGame)
    self.Load, self.LoadRow = self:CreateTitleButton(LocalizeMenu('LoadGame'), buttonTextures.LoadGame)
    self.Multiplayer = self:CreateMultiplayerButton()
    self.Options = self:CreateTitleButton(LocalizeMenu('Options'), buttonTextures.Options)

    if showCredits then
        self.Credits = self:CreateTitleButton(LocalizeMenu('Credits'), buttonTextures.Credits)
    end

    self.Exit = self:CreateTitleButton(LocalizeMenu('Exit'), buttonTextures.Exit)

    return self
end

function TitleActions:FocusDefault(hasSaves)
    local selected = if hasSaves then self.Load else self.NewGame
    selected.Root:Focus()
end

function TitleActions:CreateButtonRow()
    local row = Layout.Cell(self.Root)
    row.Size = LayoutVector.new(1, 0, 0, rowHeight)
    row.FlexShrink = 0

    return row
end

function TitleActions:CreateTitleButton(label, textures)
    local row = self:CreateButtonRow()

    if not self.HasMorrowind or not VFSService.FileExists(textures.Normal) then
        local control = TextButton.new()
        control.Label.Text = label
        control.Root.Size = LayoutVector.new(1, 0, 0, 36)
        control.Root.GridAlignSelf = Alignment.Start
        control.Root.Parent = row

        control.StateChanged:Connect(TitleActions.UpdateTextOpacity)
        TitleActions.UpdateTextOpacity(control)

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

    control.StateChanged:Connect(TitleActions.UpdateTitleImage)
    TitleActions.UpdateTitleImage(control)

    return control, row
end

function TitleActions:CreateMultiplayerButton()
    local button = TextButton.new()
    button.Label.Text = LocalizeMenu('Multiplayer')
    button.Root.Size = LayoutVector.new(1, 0, 0, 36)
    button.Root.GridAlignSelf = Alignment.Start
    button.Root.Parent = self:CreateButtonRow()

    if not self.HasMorrowind then
        button.StateChanged:Connect(TitleActions.UpdateTextOpacity)
        TitleActions.UpdateTextOpacity(button)
        return button
    end

    button.Root.Size = LayoutVector.new(1, 0, 0, rowHeight)
    button.Label.TextSize = 29
    button.Label.ZIndex = 1

    button.StateChanged:Connect(TitleActions.UpdateMultiplayerAppearance)
    TitleActions.UpdateMultiplayerAppearance(button)

    local shadow = UI.TextLabel.new()
    shadow.Text = button.Label.Text
    shadow.Font = button.Label.Font
    shadow.TextSize = button.Label.TextSize
    shadow.TextAlignH, shadow.TextAlignV = button.Label.TextAlignH, button.Label.TextAlignV
    shadow.TextColor = multiplayerColors.Shadow
    shadow.Opacity = 0.4

    local shadowLayer = UI.Frame.new()
    shadowLayer.Size = LayoutVector.new(1, 0, 1, 0)
    shadowLayer.Padding = UI.Insets.new(1, 1, 0, 0)
    shadowLayer.Parent = button.Root

    shadow.Size = LayoutVector.new(1, 1, 1, 1)
    shadow.Parent = shadowLayer

    return button
end

function TitleActions.UpdateTextOpacity(control)
    control.Label.Opacity = if not control.Root.Enabled then 0.5
        elseif control.Pressed then 0.75
        elseif control.Hovered or control.Focused then 1
        else 0.9
end

function TitleActions.UpdateTitleImage(control)
    local highlighted = control.Hovered or control.Focused

    control.Image.Source = if control.Root.Enabled and control.Pressed then control.PressedTexture
        elseif control.Root.Enabled and highlighted then control.HoverTexture
        else control.NormalTexture
end

function TitleActions.UpdateMultiplayerAppearance(control)
    control.Label.TextColor = if control.Pressed then multiplayerColors.Pressed
        elseif control.Hovered or control.Focused then multiplayerColors.Highlighted
        else multiplayerColors.Normal
    control.Label.Opacity = if control.Root.Enabled then 1 else 0.5
end

return table.freeze(TitleActions)
