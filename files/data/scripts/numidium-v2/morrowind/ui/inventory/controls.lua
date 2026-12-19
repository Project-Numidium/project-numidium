local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local MorrowindUI = UI.Morrowind
local Enum = Numidium.Enum

local Controls = {}

function Controls.CreateButton(parent, caption)
    local button = MorrowindUI.Button.new({FitWidthToContent = true})
    button.Root.Size = LayoutVector.new(0, 0, 0, 24)
    button.Label.Text = caption
    button.Root.Parent = parent

    return button
end

function Controls.CreateLabel(parent, text)
    local label = MorrowindUI.Label.new()
    label.Size = LayoutVector.new(1, 0, 0, 20)
    label.TextAlignH = Enum.Alignment.Center
    label.TextAlignV = Enum.Alignment.Center
    label.Text = text
    label.Parent = parent

    return label
end

function Controls.Contains(widget, x, y)
    local position, size = widget.AbsolutePosition, widget.AbsoluteSize

    return widget.Visible and x >= position.X and x < position.X + size.X
        and y >= position.Y and y < position.Y + size.Y
end

return table.freeze(Controls)
