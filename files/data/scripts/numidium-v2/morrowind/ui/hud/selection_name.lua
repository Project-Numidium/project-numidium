local UI = Numidium.UI
local duration = 5

local SelectionName = {}
SelectionName.__index = SelectionName

function SelectionName.new(parent)
    local self = setmetatable({}, SelectionName)
    self.Root = UI.Morrowind.Label.new(parent, '', UI.LayoutVector.new(1, 0, 0, 24))
    self.Root.Name = 'SelectionName'
    self.Root.Visible = false
    self.Remaining = 0

    return self
end

function SelectionName:Show(name)
    self.Root.Text = name
    self.Remaining = duration
end

function SelectionName:Update(dt)
    self.Remaining = math.max(0, self.Remaining - dt)
    self.Root.Visible = self.Remaining > 0
end

return table.freeze(SelectionName)
