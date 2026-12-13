local UI = OpenMW.UI
local Enum = OpenMW.Enum
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local interfaceSettings = OpenMW.Services.SettingsService.Interface
local VFSService = OpenMW.Services.VFSService
local FontService = OpenMW.Services.FontService
local Layout = require('scripts.omw-v2.ui.layout')
local Image = require('scripts.omw-v2.morrowind.ui.components.image')
local Border = require('scripts.omw-v2.morrowind.ui.components.border')
local Textures = require('scripts.omw-v2.morrowind.ui.components.textures')
local Label = require('scripts.omw-v2.morrowind.ui.components.label')
local WindowDrag = require('scripts.omw-v2.morrowind.ui.components.window_drag')
local Cursors = require('scripts.omw-v2.morrowind.ui.components.cursors')

local borderWidth = 4

local TitledWindow = {}
TitledWindow.__index = TitledWindow

function TitledWindow.new(title, options)
    local self = setmetatable({}, TitledWindow)

    self.Root = UI.Frame.new()
    self.Root.Name = 'TitledWindow'
    self.Root.Size = LayoutVector.new(0, 480, 0, 328)

    self.Background = Image.new(self.Root, 'black', fill)
    self.Background.Name = 'Background'
    self:RefreshAppearance()

    interfaceSettings:GetChangedSignal('MenuOpacity'):Connect(function()
        self:RefreshAppearance()
    end, self.Background)

    Border.new(self.Root, Textures.BorderTextures.Thick, borderWidth, true)

    local padding = UI.Insets.new(borderWidth, borderWidth, borderWidth, borderWidth)
    local body = Layout.Column(self.Root, 0, padding)
    body.ZIndex = 1

    self:CreateCaption(body, title)
    self:CreateContent(body, padding)

    local interaction = WindowDrag.new(self.Root, self.Caption, Cursors, borderWidth, options or {})

    return table.freeze({
        Root = self.Root,
        Heading = self.Heading,
        RefreshAppearance = function() self:RefreshAppearance() end,
        FitViewport = interaction.FitViewport,
        CancelDrag = interaction.CancelDrag,
    })
end

function TitledWindow:RefreshAppearance()
    self.Background.Opacity = interfaceSettings.MenuOpacity
end

function TitledWindow:CreateCaption(body, title)
    self.Caption = UI.Flex.new()
    self.Caption.Name = 'Caption'
    self.Caption.Size = LayoutVector.new(0, 0, 0, 20)
    self.Caption.FlexAlignItems = Enum.Alignment.Stretch
    self.Caption.Parent = body

    self:CreateCaptionBlock()

    self.Heading = Label.new()
    self.Heading.Name = 'Heading'
    self.Heading.Text = title or ''
    self.Heading.TextAlignH = Enum.Alignment.Center
    self.Heading.TextAlignV = Enum.Alignment.Center

    -- Center one pixel above the middle of the 20-pixel artwork.
    self.Heading.FlexAlignSelf = Enum.Alignment.Start

    local fontOptions = {Font = self.Heading.Font, TextSize = self.Heading.TextSize}
    local textSize = FontService:MeasureText(self.Heading.Text, fontOptions)

    self.Heading.Size = LayoutVector.new(0, textSize.X + 24, 0, 18)
    self.Heading.Parent = self.Caption

    self:CreateCaptionBlock()
end

function TitledWindow:CreateCaptionBlock()
    local block = UI.Frame.new()
    block.Size = LayoutVector.new(0, 0, 0, 0)
    block.FlexGrow = 1
    block.Parent = self.Caption

    local captionTextures = Textures.BorderTextures.Caption

    if VFSService.FileExists(captionTextures.Middle) then
        local face = Layout.Cell(block, UI.Insets.new(2, 2, 2, 2))
        Image.new(face, captionTextures.Middle, fill, true)
    end

    Border.new(block, captionTextures, 2, true)
end

function TitledWindow:CreateContent(body, padding)
    local inner = UI.Frame.new()
    inner.Name = 'InnerFrame'
    inner.Size = LayoutVector.new(0, 0, 0, 0)
    inner.FlexGrow = 1
    inner.Parent = body

    Border.new(inner, Textures.BorderTextures.Thick, borderWidth, true)

    local content = UI.Frame.new()
    content.Name = 'InnerContent'
    content.Size = fill
    content.Parent = Layout.Cell(inner, padding)
end

return table.freeze({new = TitledWindow.new})
