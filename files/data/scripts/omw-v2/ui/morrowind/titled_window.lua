local UI = OpenMW.UI
local Enum = OpenMW.Enum
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local interfaceSettings = OpenMW.Services.SettingsService.Interface
local VFSService = OpenMW.Services.VFSService
local FontService = OpenMW.Services.FontService
local Layout = require('scripts.omw-v2.ui.layout')
local Image = require('scripts.omw-v2.ui.morrowind.image')
local Border = require('scripts.omw-v2.ui.morrowind.border')
local Textures = require('scripts.omw-v2.ui.morrowind.textures')
local Label = require('scripts.omw-v2.ui.morrowind.label')
local WindowDrag = require('scripts.omw-v2.ui.morrowind.window_drag')
local Cursors = require('scripts.omw-v2.ui.morrowind.cursors')

local function CreateCaptionBlock(caption)
    local block = UI.Frame.new()
    block.Size = LayoutVector.new(0, 0, 0, 0)
    block.FlexGrow = 1
    block.Parent = caption

    local captionTextures = Textures.BorderTextures.Caption

    if VFSService.FileExists(captionTextures.Middle) then
        local face = Layout.Cell(block, UI.Insets.new(2, 2, 2, 2))
        Image.new(face, captionTextures.Middle, fill, true)
    end

    Border.new(block, captionTextures, 2, true)
end

local function CreateTitledWindow(title, options)
    local borderWidth = 4

    local root = UI.Frame.new()
    root.Name = 'TitledWindow'
    root.Size = LayoutVector.new(0, 480, 0, 328)

    local background = Image.new(root, 'black', fill)
    background.Name = 'Background'
    background.Opacity = interfaceSettings.MenuOpacity

    interfaceSettings:GetChangedSignal('MenuOpacity'):Connect(function(value)
        background.Opacity = value
    end, background)

    Border.new(root, Textures.BorderTextures.Thick, borderWidth, true)

    local body = Layout.Column(root, 0, UI.Insets.new(borderWidth, borderWidth, borderWidth, borderWidth))
    body.ZIndex = 1

    local caption = UI.Flex.new()
    caption.Name = 'Caption'
    caption.Size = LayoutVector.new(0, 0, 0, 20)
    caption.FlexAlignItems = Enum.Alignment.Stretch
    caption.Parent = body

    CreateCaptionBlock(caption)

    local heading = Label.new()
    heading.Name = 'Heading'
    heading.Text = title or ''
    heading.TextAlignH = Enum.Alignment.Center
    heading.TextAlignV = Enum.Alignment.Center

    -- Center one pixel above the middle of the 20-pixel artwork.
    heading.FlexAlignSelf = Enum.Alignment.Start

    local textSize = FontService:MeasureText(heading.Text, {Font = heading.Font, TextSize = heading.TextSize})

    heading.Size = LayoutVector.new(0, textSize.X + 24, 0, 18)
    heading.Parent = caption

    CreateCaptionBlock(caption)

    local inner = UI.Frame.new()
    inner.Name = 'InnerFrame'
    inner.Size = LayoutVector.new(0, 0, 0, 0)
    inner.FlexGrow = 1
    inner.Parent = body

    Border.new(inner, Textures.BorderTextures.Thick, borderWidth, true)

    local content = UI.Frame.new()
    content.Name = 'InnerContent'
    content.Size = fill
    content.Parent = Layout.Cell(inner,
        UI.Insets.new(borderWidth, borderWidth, borderWidth, borderWidth))

    local interaction = WindowDrag.new(root, caption, Cursors, borderWidth, options or {})

    return table.freeze({
        Root = root,
        Heading = heading,
        RefreshAppearance = function() background.Opacity = interfaceSettings.MenuOpacity end,
        FitViewport = interaction.FitViewport,
        CancelDrag = interaction.CancelDrag,
    })
end

return table.freeze({new = CreateTitledWindow})
