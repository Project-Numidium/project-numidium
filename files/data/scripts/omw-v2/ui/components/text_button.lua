local UI = OpenMW.UI
local Alignment = OpenMW.Enum.Alignment
local LayoutVector = UI.LayoutVector
local Button = require('scripts.omw-v2.ui.components.button')

local TextButton = {}

function TextButton.new()
    local control = Button.new()

    local label = UI.TextLabel.new()
    label.TextAlignH = Alignment.Center
    label.TextAlignV = Alignment.Center
    label.Size = LayoutVector.new(1, 0, 1, 0)
    label.Parent = control.Root

    control.Label = label

    return control
end

return table.freeze(TextButton)
