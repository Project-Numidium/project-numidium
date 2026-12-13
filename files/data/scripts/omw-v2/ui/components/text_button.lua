local UI = OpenMW.UI
local Alignment = OpenMW.Enum.Alignment
local LayoutVector = UI.LayoutVector
local Button = require('scripts.omw-v2.ui.components.button')

local function new()
    local Control = Button.new()
    local Label = UI.TextLabel.new()
    Label.TextAlignH = Alignment.Center
    Label.TextAlignV = Alignment.Center
    Label.Size = LayoutVector.new(1, 0, 1, 0)
    Label.Parent = Control.Root
    Control.Label = Label
    return Control
end

return table.freeze({ new = new })
