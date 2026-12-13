local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector

local function CreateTextLabel(parent, text, size, position, name)
    local label = UI.TextLabel.new()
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

return table.freeze({new = CreateTextLabel})
