local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Enum = OpenMW.Enum
local thinBorderWidth = 2
local Layout = require('scripts.omw-v2.ui.layout')
local Image = require('scripts.omw-v2.ui.morrowind.image')
local Border = require('scripts.omw-v2.ui.morrowind.border')
local Textures = require('scripts.omw-v2.ui.morrowind.textures')
local ThemedTextButton = require('scripts.omw-v2.ui.morrowind.themed_text_button')

local DropdownButton = {}

function DropdownButton.new()
    local button = ThemedTextButton.new()

    local fields = Layout.Grid(button.Root,
        {GridTrack.Fraction(1), GridTrack.Pixels(14)},
        {GridTrack.Fraction(1)},
        UI.Insets.new(6, 0, 7, 0))
    fields.GridColumnGap = 7

    button.Label.Parent = fields
    button.Label.TextAlignH = Enum.Alignment.Start

    Border.new(button.Root, Textures.BorderTextures.Thin, thinBorderWidth)

    local arrow = Image.new(fields, Textures.ScrollTextures.Vertical.Forward, LayoutVector.new(0, 14, 0, 11))
    arrow.GridColumn = 2
    arrow.GridAlignSelf = Enum.Alignment.Center

    return button
end

return table.freeze(DropdownButton)
