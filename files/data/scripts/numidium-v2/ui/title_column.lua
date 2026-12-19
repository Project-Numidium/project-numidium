local UI = Numidium.UI
local Alignment = Numidium.Enum.Alignment
local LayoutVector = UI.LayoutVector
local TextButton = require('scripts.numidium-v2.ui.components.text_button')
local Layout = require('scripts.numidium-v2.ui.layout')

local TitleColumn = {}
TitleColumn.__index = TitleColumn

function TitleColumn.new()
    local self = setmetatable({}, TitleColumn)

    self.Root = UI.Flex.new()
    self.Root.FlexDirection = Numidium.Enum.FlexDirection.Column
    self.Root.FitHeightToContent = true
    self.Root.GridAlignSelf, self.Root.GridJustifySelf = Alignment.End, Alignment.Center

    return self
end

function TitleColumn:FocusDefault(hasSaves)
    local selected = if hasSaves then self.Load else self.NewGame
    selected.Root:Focus()
end

function TitleColumn:CreateButtonRow()
    local row = Layout.Cell(self.Root)
    row.Size = LayoutVector.new(1, 0, 0, 48)
    row.FlexShrink = 0

    return row
end

function TitleColumn:CreateTextButton(label)
    local row = self:CreateButtonRow()

    local control = TextButton.new()
    control.Label.Text = label
    control.Root.Size = LayoutVector.new(1, 0, 0, 36)
    control.Root.GridAlignSelf = Alignment.Start
    control.Root.Parent = row

    control.StateChanged:Connect(TitleColumn.UpdateTextOpacity)
    TitleColumn.UpdateTextOpacity(control)

    return control, row
end

function TitleColumn.UpdateTextOpacity(control)
    control.Label.Opacity = if not control.Root.Enabled then 0.5
        elseif control.Pressed then 0.75
        elseif control.Hovered or control.Focused then 1
        else 0.9
end

return table.freeze(TitleColumn)
