local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Artwork = require('scripts.numidium-v2.oblivion.ui.components.artwork')
local Button = require('scripts.numidium-v2.oblivion.ui.components.button')
local Theme = require('scripts.numidium-v2.oblivion.ui.theme')

local Slider = {}
Slider.__index = Slider

function Slider.new(parent, changed, vertical)
    local self = setmetatable({}, Slider)
    self.Vertical = vertical
    self.Changed = changed
    self.Step = 1
    self.Minimum = 0
    self.Maximum = 1
    self.Value = 0

    if vertical then
        self.Root = UI.Frame.new()
        self.Root.Name = 'ScrollBar'
    else
        self.Button = Button.new('Slider', '')
        self.Button.ClickSound = nil
        self.Root = self.Button.Root
    end

    self.Root.Parent = parent
    self.Root.PointerDown:Connect(function(event)
        if event.ButtonName == 'Left' then
            self:OnPointerDown(event)
        end
    end)
    self.Root.PointerMove:Connect(function(event) self:OnPointerMove(event) end)
    self.Root.PointerUp:Connect(function(event)
        if event.ButtonName == 'Left' then
            self:EndDrag(event)
        end
    end)
    self.Root.TouchDown:Connect(function(event) self:OnPointerDown(event) end)
    self.Root.TouchMove:Connect(function(event) self:OnPointerMove(event) end)
    self.Root.TouchUp:Connect(function(event) self:EndDrag(event) end)
    self.Root.InputCancelled:Connect(function() self.Drag = nil end)
    self.Root.KeyDown:Connect(function(event) self:OnInput(event.ScanCodeName) end)
    self.Root.KeyRepeated:Connect(function(event) self:OnInput(event.ScanCodeName) end)
    self.Root.GamepadButtonDown:Connect(function(event) self:OnInput(event.ButtonName) end)
    return self
end

function Slider:OnInput(key)
    if key == 'Left' or key == 'dpleft' then
        self:SetValue(self.Value - 1)
    elseif key == 'Right' or key == 'dpright' then
        self:SetValue(self.Value + 1)
    end
end

function Slider:SetRange(minimum, maximum, value)
    self.Minimum = minimum
    self.Maximum = maximum
    self.Value = math.clamp(value, minimum, maximum)
    self:UpdateThumb()
end

function Slider:SetValue(value)
    value = math.clamp(math.round(value), self.Minimum, self.Maximum)
    if self.Value ~= value then
        self.Value = value
        self:UpdateThumb()
        self.Changed(value)
    end
end

function Slider:UpdateThumb()
    if not self.Thumb then
        return
    end

    local fraction = (self.Value - self.Minimum) / math.max(1, self.Maximum - self.Minimum)
    self.Center = self.Inset + math.round(fraction * self.Travel)
    local start = self.Center - math.floor(self.ThumbLength / 2)

    self.Thumb.Position = if self.Vertical then LayoutVector.new(0, 0, 0, start) else LayoutVector.new(0, start, 0, self.Top)
end

function Slider:OnPointerDown(event)
    local position = if self.Vertical then event.LocalY else event.LocalX

    if not self.Vertical then
        Theme.PlaySound(Theme.Sounds.Accept)
    end

    if position < self.Cap or position > self.Length - self.Cap then
        self:SetValue(self.Value + (if position < self.Cap then -self.Step else self.Step))
        return
    end

    local offset = position - self.Center
    self.Drag = {
        Id = event.DeviceId, Finger = event.FingerId,
        Offset = if math.abs(offset) <= self.ThumbLength / 2 then offset else 0,
    }
    self:OnPointerMove(event)
end

function Slider:OnPointerMove(event)
    if self.Drag and self.Drag.Id == event.DeviceId and self.Drag.Finger == event.FingerId then
        local position = if self.Vertical then event.LocalY else event.LocalX
        local fraction = (position - self.Drag.Offset - self.Inset) / self.Travel

        self:SetValue(self.Minimum + fraction * (self.Maximum - self.Minimum))
    end
end

function Slider:EndDrag(event)
    if self.Drag and self.Drag.Id == event.DeviceId and self.Drag.Finger == event.FingerId then
        self:OnPointerMove(event)
        self.Drag = nil
    end
end

function Slider:CreateTrack(length, cap, thumb, cross, top)
    if self.Track then
        self.Track:Destroy()
    end

    self.Length = length
    self.Cap = cap
    self.ThumbLength = thumb
    self.Top = top
    self.Inset = cap + math.floor(thumb / 2)
    self.Travel = math.max(1, length - self.Inset * 2)
    self.Track = UI.Frame.new()
    self.Track.Size = LayoutVector.new(1, 0, 1, 0)
    self.Track.ZIndex = 1
    self.Track.Parent = self.Root

    self.Thumb = UI.Frame.new()
    self.Thumb.ZIndex = 2
    self.Thumb.Size = if self.Vertical then LayoutVector.new(0, cross, 0, thumb) else LayoutVector.new(0, thumb, 0, cross)
    self.Thumb.Parent = self.Track
    self:UpdateThumb()
end

function Slider:Resize(width, scale)
    local function Pixels(n)
        return math.round(n * scale)
    end

    local length = width + Pixels(20)
    Button.ResizeFloating(self.Button, Pixels(24), scale, length)
    self:CreateTrack(length, Pixels(59), Pixels(39), Pixels(34), Pixels(17))

    local parts = Theme.SliderParts
    local left, right = Pixels(59), length - Pixels(60)

    Artwork.Region(self.Track, Theme.SliderTrack, scale, left, Pixels(27), right - left, Pixels(16))
    Artwork.Region(self.Track, parts, scale, Pixels(10), Pixels(16), Pixels(50), Pixels(37))
    Artwork.Region(self.Track, parts, scale, right, Pixels(16), Pixels(51), Pixels(42), Pixels(128))
    Artwork.Region(self.Thumb, parts, scale, 0, 0, Pixels(39), Pixels(34), Pixels(64))
end

return table.freeze(Slider)
