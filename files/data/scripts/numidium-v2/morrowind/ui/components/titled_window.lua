local UI = Numidium.UI
local Enum = Numidium.Enum
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local interfaceSettings = Numidium.Services.SettingsService.Interface
local VFSService = Numidium.Services.VFSService
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Border = require('scripts.numidium-v2.morrowind.ui.components.border')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local Label = require('scripts.numidium-v2.morrowind.ui.components.label')
local WindowDrag = require('scripts.numidium-v2.morrowind.ui.components.window_drag')
local Cursors = require('scripts.numidium-v2.morrowind.ui.components.cursors')

local Button = require('scripts.numidium-v2.ui.components.button')
local Signal = require('scripts.numidium-v2.signal')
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
    self.PinnedChanged = Signal.new()

    if options and options.Pinnable then
        self:CreatePin(options.Pinned == true)
    end

    self:CreateContent(body, padding)

    local interaction = WindowDrag.new(self.Root, self.Caption, Cursors, borderWidth, options or {})

    return table.freeze({
        Root = self.Root,
        Heading = self.Heading,
        PinnedChanged = self.PinnedChanged.Event,
        SetPinned = function(pinned) self:SetPinned(pinned) end,
        RefreshAppearance = function() self:RefreshAppearance() end,
        UseSavedBounds = interaction.UseSavedBounds,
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

    if title == nil then
        return
    end

    self.Heading = Label.new()
    self.Heading.Name = 'Heading'
    self.Heading.Text = title or ''
    self.Heading.TextAlignH = Enum.Alignment.Center
    self.Heading.TextAlignV = Enum.Alignment.Center

    -- Center one pixel above the middle of the 20-pixel artwork.
    self.Heading.FlexAlignSelf = Enum.Alignment.Start

    self.Heading.Size = LayoutVector.new(0, 0, 0, 18)
    self.Heading.Padding = UI.Insets.new(12, 0, 12, 0)
    self.Heading.FitWidthToContent = true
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

local function CreatePinFace(parent, textures)
    local face = UI.Frame.new()
    face.Size = fill
    face.Parent = parent

    local center = Layout.Cell(face, UI.Insets.new(2, 2, 2, 2))
    Image.new(center, textures.Center, fill)
    Border.new(face, textures, 2)

    return face
end

function TitledWindow:CreatePin(pinned)
    local overlay = Layout.Row(self.Root, 0, UI.Insets.new(borderWidth, borderWidth, borderWidth, 0))
    overlay.Size = LayoutVector.new(1, 0, 0, borderWidth + 20)
    overlay.FlexJustifyContent = Enum.Justification.End
    overlay.ZIndex = 2

    local button = Button.new()
    button.Root.Name = 'Pin'
    button.Root.Size = LayoutVector.new(0, 19, 0, 19)
    button.Root.FlexAlignSelf = Enum.Alignment.Start
    button.Root.Parent = overlay

    self.PinUp = CreatePinFace(button.Root, Textures.BorderTextures.PinUp)
    self.PinDown = CreatePinFace(button.Root, Textures.BorderTextures.PinDown)
    self:SetPinned(pinned)

    button.Activated:Connect(function()
        self:SetPinned(not self.Pinned)
        self.PinnedChanged:Fire(self.Pinned)
    end)
end

function TitledWindow:SetPinned(pinned)
    if not self.PinUp or self.Pinned == pinned then
        return
    end

    self.Pinned = pinned
    self.PinUp.Visible = not pinned
    self.PinDown.Visible = pinned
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
