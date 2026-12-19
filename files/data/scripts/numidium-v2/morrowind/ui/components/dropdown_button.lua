local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Enum = Numidium.Enum
local thinBorderWidth = 2
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Border = require('scripts.numidium-v2.morrowind.ui.components.border')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local ThemedTextButton = require('scripts.numidium-v2.morrowind.ui.components.themed_text_button')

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
