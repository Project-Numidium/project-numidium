local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Constants = require('scripts.numidium-v2.morrowind.ui.constants')

local Label = {}

function Label.new(parent, text, size, position, name)
    local label = UI.TextLabel.new()
    label.TextColor = Constants.HeaderColor
    label.Size = size or LayoutVector.new(0, 160, 0, 22)

    if text then
        label.Text = text
    end

    if position then
        label.Position = position
    end

    if name then
        label.Name = name
    end

    label.Parent = parent

    return label
end

return table.freeze(Label)
