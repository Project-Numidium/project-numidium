local UI = OpenMW.UI
local LayoutVector = UI.LayoutVector

local function CreateTextLabel(Parent, Text, Size, Position, Name)
    local Label = UI.TextLabel.new()
    Label.Size = Size or LayoutVector.new(0, 160, 0, 22)
    if Text then Label.Text = Text end
    if Position then Label.Position = Position end
    if Name then Label.Name = Name end
    Label.Parent = Parent
    return Label
end

return table.freeze({new = CreateTextLabel})
