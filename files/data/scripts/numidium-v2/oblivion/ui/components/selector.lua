local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')

local Selector = {}
Selector.__index = Selector

function Selector.new(parent, changed)
    local self = setmetatable({}, Selector)
    self.Button = Button.new('Selector', '')
    self.Root = self.Button.Root
    self.Root.Parent = parent
    self.Changed = changed

    self.Button.Activated:Connect(function(event)
        local left = event and event.LocalX and event.LocalX < self.Root.AbsoluteSize.X / 2
        self:Step(if left then -1 else 1)
    end)
    self.Root.KeyDown:Connect(function(event) self:OnInput(event.ScanCodeName) end)
    self.Root.GamepadButtonDown:Connect(function(event) self:OnInput(event.ButtonName) end)
    return self
end

function Selector:OnInput(key)
    if key == 'Left' or key == 'dpleft' or key == 'Right' or key == 'dpright' then
        Theme.PlaySound(Theme.Sounds.Accept)
        self:Step(if key == 'Left' or key == 'dpleft' then -1 else 1)
    end
end

function Selector:Step(direction)
    self.Changed(direction)
end

function Selector:Resize(width, scale)
    local textWidth = math.max(1, width - math.round(256 * scale))
    local size = math.max(1, math.round(28 * scale))
    local measured = Numidium.Services.FontService:MeasureText(self.Button.Label.Text, {TextSize = size}).X

    size = math.max(1, math.floor(size * math.min(1, textWidth / math.max(measured, 1))))
    Button.ResizeFloating(self.Button, size, scale, width + math.round(20 * scale))
    if self.Arrows then
        self.Arrows:Destroy()
    end

    self.Arrows = UI.Frame.new()
    self.Arrows.Size = LayoutVector.new(1, 0, 1, 0)
    self.Arrows.ZIndex = 1
    self.Arrows.Parent = self.Root

    local margin = math.round(10 * scale)
    local height = math.round(37 * scale)

    Artwork.Region(self.Arrows, Theme.Previous, scale, margin, math.round(14 * scale), math.round(124 * scale), height)
    Artwork.Region(self.Arrows, Theme.Next, scale, width + margin - math.round(121 * scale), math.round(14 * scale), math.round(121 * scale), height)
end

return table.freeze(Selector)
