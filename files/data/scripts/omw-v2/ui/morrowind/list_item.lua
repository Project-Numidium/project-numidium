local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector
local GridTrack = UI.GridTrack
local Enum = OpenMW.Enum
local FontService = OpenMW.Services.FontService
local Layout = require('scripts.omw-v2.ui.layout')
local Label = require('scripts.omw-v2.ui.morrowind.label')
local ThemedTextButton = require('scripts.omw-v2.ui.morrowind.themed_text_button')

local RowHeight

local function GetRowHeight()
    RowHeight = RowHeight or FontService:MeasureText('Ag').Y + 2
    return RowHeight
end

local function CreateListItem(LeadingText)
    local Leading = if LeadingText then Label.new() else nil
    local Item = ThemedTextButton.new(Leading)
    Item.Root.Size = LayoutVector.new(0, 140, 0, GetRowHeight())
    Item.Label.TextAlignH = Enum.Alignment.Start
    if Leading then
        local Fields = Layout.Grid(Item.Root, {GridTrack.Fraction(.62), GridTrack.Fraction(.38)}, {GridTrack.Fraction(1)})
        local LeadingCell = Layout.Cell(Fields, UI.Insets.new(2, 0, 4, 0))
        local BindingCell = Layout.Cell(Fields, UI.Insets.new(0, 0, 2, 0))
        Leading.Text = LeadingText
        Leading.TextAlignV = Enum.Alignment.Center
        Leading.Parent = LeadingCell
        Item.Label.Parent = BindingCell
        Item.Label.TextAlignH = Enum.Alignment.End
    else
        Item.Label.Parent = Layout.Cell(Item.Root, UI.Insets.new(2, 0, 2, 0))
    end
    return Item
end

return table.freeze({new = CreateListItem, GetHeight = GetRowHeight})
