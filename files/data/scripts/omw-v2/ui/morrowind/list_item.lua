local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Enum = OpenMW.Enum
local FontService = OpenMW.Services.FontService
local Layout = require('scripts.omw-v2.ui.layout')
local Label = require('scripts.omw-v2.ui.morrowind.label')
local ThemedTextButton = require('scripts.omw-v2.ui.morrowind.themed_text_button')

local rowHeight

local function GetRowHeight()
    rowHeight = rowHeight or FontService:MeasureText('Ag').Y + 2
    return rowHeight
end

local function CreateListItem(leadingText)
    local leading = if leadingText then Label.new() else nil

    local item = ThemedTextButton.new(leading)
    item.Root.Size = LayoutVector.new(0, 140, 0, GetRowHeight())
    item.Label.TextAlignH = Enum.Alignment.Start

    if leading then
        local fields = Layout.Grid(item.Root, {GridTrack.Fraction(.62), GridTrack.Fraction(.38)}, {GridTrack.Fraction(1)})
        local leadingCell = Layout.Cell(fields, UI.Insets.new(2, 0, 4, 0))
        local bindingCell = Layout.Cell(fields, UI.Insets.new(0, 0, 2, 0))

        leading.Text = leadingText
        leading.TextAlignV = Enum.Alignment.Center
        leading.Parent = leadingCell

        item.Label.Parent = bindingCell
        item.Label.TextAlignH = Enum.Alignment.End
    else
        item.Label.Parent = Layout.Cell(item.Root, UI.Insets.new(2, 0, 2, 0))
    end

    return item
end

return table.freeze({new = CreateListItem, GetHeight = GetRowHeight})
