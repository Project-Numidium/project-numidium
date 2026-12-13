local UI = OpenMW.UI
local Enum = OpenMW.Enum
local LayoutVector = UI.LayoutVector
local Fill = LayoutVector.new(1, 0, 1, 0)
local InterfaceSettings = OpenMW.Services.SettingsService.Interface
local VFSService = OpenMW.Services.VFSService
local FontService = OpenMW.Services.FontService
local Layout = require('scripts.omw-v2.ui.layout')
local Image = require('scripts.omw-v2.ui.morrowind.image')
local Border = require('scripts.omw-v2.ui.morrowind.border')
local Textures = require('scripts.omw-v2.ui.morrowind.textures')
local Label = require('scripts.omw-v2.ui.morrowind.label')
local WindowDrag = require('scripts.omw-v2.ui.morrowind.window_drag')
local Cursors = require('scripts.omw-v2.ui.morrowind.cursors')

local function CreateCaptionBlock(Caption)
    local Block = UI.Frame.new()
    Block.Size = LayoutVector.new(0, 0, 0, 0)
    Block.FlexGrow = 1
    Block.Parent = Caption
    local CaptionTextures = Textures.BorderTextures.Caption
    if VFSService.FileExists(CaptionTextures.Middle) then
        local Face = Layout.Cell(Block, UI.Insets.new(2, 2, 2, 2))
        Image.new(Face, CaptionTextures.Middle, Fill, true)
    end
    Border.new(Block, CaptionTextures, 2, true)
end

local function CreateTitledWindow(Title, Options)
    local BorderWidth = 4
    local Root = UI.Frame.new()
    Root.Name = 'TitledWindow'
    Root.Size = LayoutVector.new(0, 480, 0, 328)
    local Background = Image.new(Root, 'black', Fill)
    Background.Name = 'Background'
    Background.Opacity = InterfaceSettings.MenuOpacity
    InterfaceSettings:GetChangedSignal('MenuOpacity'):Connect(function(Value)
        Background.Opacity = Value
    end, Background)
    Border.new(Root, Textures.BorderTextures.Thick, BorderWidth, true)

    local Body = Layout.Column(Root, 0, UI.Insets.new(BorderWidth, BorderWidth, BorderWidth, BorderWidth))
    Body.ZIndex = 1

    local Caption = UI.Flex.new()
    Caption.Name = 'Caption'
    Caption.Size = LayoutVector.new(0, 0, 0, 20)
    Caption.FlexAlignItems = Enum.Alignment.Stretch
    Caption.Parent = Body

    CreateCaptionBlock(Caption)
    local Heading = Label.new()
    Heading.Name = 'Heading'
    Heading.Text = Title or ''
    Heading.TextAlignH = Enum.Alignment.Center
    Heading.TextAlignV = Enum.Alignment.Center
    -- Center one pixel above the middle of the 20-pixel artwork.
    Heading.FlexAlignSelf = Enum.Alignment.Start
    local TextSize = FontService:MeasureText(Heading.Text, {Font = Heading.Font, TextSize = Heading.TextSize})
    Heading.Size = LayoutVector.new(0, TextSize.X + 24, 0, 18)
    Heading.Parent = Caption
    CreateCaptionBlock(Caption)

    local Inner = UI.Frame.new()
    Inner.Name = 'InnerFrame'
    Inner.Size = LayoutVector.new(0, 0, 0, 0)
    Inner.FlexGrow = 1
    Inner.Parent = Body
    Border.new(Inner, Textures.BorderTextures.Thick, BorderWidth, true)

    local Content = UI.Frame.new()
    Content.Name = 'InnerContent'
    Content.Size = Fill
    Content.Parent = Layout.Cell(Inner,
        UI.Insets.new(BorderWidth, BorderWidth, BorderWidth, BorderWidth))

    local Interaction = WindowDrag.new(Root, Caption, Cursors, BorderWidth, Options or {})
    return table.freeze({
        Root = Root,
        Heading = Heading,
        RefreshAppearance = function() Background.Opacity = InterfaceSettings.MenuOpacity end,
        FitViewport = Interaction.FitViewport,
        CancelDrag = Interaction.CancelDrag,
    })
end

return table.freeze({new = CreateTitledWindow})
