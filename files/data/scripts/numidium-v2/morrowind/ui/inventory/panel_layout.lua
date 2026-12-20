local UI = Numidium.UI
local Theme = UI.Morrowind
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local PanelLayout = {}

function PanelLayout.Label(parent, caption, right)
    local label = Theme.Label.new(parent, caption, LayoutVector.new(0, 0, 1, 0))
    label.TextAlignH = if right then Numidium.Enum.Alignment.End else Numidium.Enum.Alignment.Start
    label.TextAlignV = Numidium.Enum.Alignment.Center
    label.TextColor = Theme.Constants.TextColor
    label.FlexGrow = 1

    return label
end

function PanelLayout.Row(parent, indent)
    local row = Layout.Row(parent, 4, UI.Insets.new(indent or 0, 0, 0, 0))
    row.Size = LayoutVector.new(1, 0, 0, 18)

    return row
end

function PanelLayout.Section(parent, height)
    local frame = Theme.Box.new(parent, LayoutVector.new(1, 0, 0, height))

    if height == 0 then
        frame.FlexGrow = 1
    end

    return Layout.Column(frame, 0, UI.Insets.new(8, 5, 5, 5))
end

function PanelLayout.Scroll(parent)
    local frame = Theme.Box.new(parent)
    local scroll = Theme.ScrollPanel.new()

    scroll.Root.Parent = Layout.Cell(frame, UI.Insets.new(7, 6, 5, 6))
    scroll.Content.FitHeightToContent = true

    return scroll, frame
end

function PanelLayout.Group(parent, title, divider, detail)
    if divider then
        local line = Layout.Cell(parent, UI.Insets.new(10, 8, 4, 8))
        line.Size = LayoutVector.new(1, 0, 0, 18)
        Image.new(line, Textures.BorderTextures.Thin.Top, LayoutVector.new(1, 0, 1, 0), true)
    end

    local row = PanelLayout.Row(parent)
    local heading = PanelLayout.Label(row, title)
    heading.TextColor = Numidium.Colors:FromHex('#dfc99f')

    if detail then
        PanelLayout.Label(row, detail, true).TextColor = heading.TextColor
    end
end

return table.freeze(PanelLayout)
