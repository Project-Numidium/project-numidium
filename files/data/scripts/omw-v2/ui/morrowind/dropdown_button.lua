local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Enum = OpenMW.Enum
local ThinBorderWidth = 2
local Layout = require('scripts.omw-v2.ui.layout')
local Image = require('scripts.omw-v2.ui.morrowind.image')
local Border = require('scripts.omw-v2.ui.morrowind.border')
local Textures = require('scripts.omw-v2.ui.morrowind.textures')
local ThemedTextButton = require('scripts.omw-v2.ui.morrowind.themed_text_button')

local function CreateDropdownButton()
    local Button = ThemedTextButton.new()
    local Fields = Layout.Grid(Button.Root,
        {GridTrack.Fraction(1), GridTrack.Pixels(14)},
        {GridTrack.Fraction(1)},
        UI.Insets.new(6, 0, 7, 0))
    Fields.GridColumnGap = 7
    Button.Label.Parent = Fields
    Button.Label.TextAlignH = Enum.Alignment.Start
    Border.new(Button.Root, Textures.BorderTextures.Thin, ThinBorderWidth)
    local Arrow = Image.new(Fields, Textures.ScrollTextures.Vertical.Forward, LayoutVector.new(0, 14, 0, 11))
    Arrow.GridColumn = 2
    Arrow.GridAlignSelf = Enum.Alignment.Center
    return Button
end

return table.freeze({new = CreateDropdownButton})
