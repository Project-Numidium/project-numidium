local UI = Numidium.UI
local MorrowindUI = UI.Morrowind
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local GridTrack = UI.GridTrack
local center = Numidium.Enum.Alignment.Center

local DialogControls = {}

function DialogControls.CreateLayout(content, headerHeight)
    local shell = Layout.Grid(content, {GridTrack.Fraction(1)},
        {GridTrack.Pixels(headerHeight or 24), GridTrack.Pixels(8), GridTrack.Fraction(1), GridTrack.Pixels(8), GridTrack.Pixels(24)},
        UI.Insets.new(8, 6, 8, 6))

    local header = Layout.Cell(shell)
    header.GridRow = 1

    local body = Layout.Grid(shell, {GridTrack.Fraction(.54), GridTrack.Fraction(.46)}, {GridTrack.Fraction(1)})
    body.GridRow = 3
    body.GridColumnGap = 8

    local footer = Layout.Row(shell, 8)
    footer.Name = 'Footer'
    footer.GridRow = 5
    footer.FlexAlignItems = center

    return header, body, footer
end

function DialogControls.CreateButton(container, name, caption, width)
    local item = MorrowindUI.Button.new({FitWidthToContent = width == nil})
    item.Root.Name = name
    item.Root.Size = LayoutVector.new(0, width or 0, 0, 24)
    item.Root.Parent = container
    item.Label.Text = caption

    return item
end

return table.freeze(DialogControls)
