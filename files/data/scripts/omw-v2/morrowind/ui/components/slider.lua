local UI = OpenMW.UI
local GridTrack = UI.GridTrack
local LayoutVector = UI.LayoutVector
local fill = LayoutVector.new(1, 0, 1, 0)
local SoundService = OpenMW.Services.SoundService
local thinBorderWidth = 2
local Layout = require('scripts.omw-v2.ui.layout')
local Signal = require('scripts.omw-v2.signal')
local Image = require('scripts.omw-v2.morrowind.ui.components.image')
local Box = require('scripts.omw-v2.morrowind.ui.components.box')
local Textures = require('scripts.omw-v2.morrowind.ui.components.textures')

local side = 18
local thumbWidth = 30
local paths = Textures.ScrollTextures.Horizontal

local Slider = {}
Slider.__index = Slider

function Slider.new()
    local self = setmetatable({}, Slider)

    self.Root = UI.Frame.new()
    self.Root.Size = LayoutVector.new(0, 160, 0, 18)
    self.Root.Selectable = true

    self.Fields = Layout.Grid(self.Root,
        {GridTrack.Pixels(side), GridTrack.Fraction(1), GridTrack.Pixels(side)},
        {GridTrack.Fraction(1)})

    self:CreateArrowButton(paths.Back, 1, UI.Insets.new(0, 0, 4, 0))

    local track = Box.new(self.Fields)
    track.GridColumn = 2

    self.TrackInterior = UI.Frame.new()
    self.TrackInterior.Name = 'TrackInterior'
    self.TrackInterior.Parent = Layout.Cell(track,
        UI.Insets.new(thinBorderWidth, thinBorderWidth, thinBorderWidth, thinBorderWidth))

    self:CreateArrowButton(paths.Forward, 3, UI.Insets.new(4, 0, 0, 0))

    self.Thumb = Image.new(self.TrackInterior, paths.Thumb, LayoutVector.new(0, thumbWidth, 1, 0))
    self.Thumb.Name = 'Thumb'

    self.Values = {Minimum = 0, Maximum = 1, Step = 0.01, Value = 0}
    self.Changes = Signal.new()
    self.Destroyed = false

    local properties = {
        Root = self.Root,
        Focus = function() self.Root:Focus() end,
        Destroy = function() self:Destroy() end,
        ValueChanged = self.Changes.Event,
    }

    self.Root.PointerDown:Connect(function(event)
        if event.ButtonName == 'Left' then
            self:OnPointerDown(event)
        end
    end)
    self.Root.PointerMove:Connect(function(event) self:OnPointerMove(event) end)
    self.Root.PointerUp:Connect(function(event)
        if event.ButtonName == 'Left' then
            self:OnPointerUp(event)
        end
    end)
    self.Root.TouchDown:Connect(function(event) self:OnPointerDown(event) end)
    self.Root.TouchMove:Connect(function(event) self:OnPointerMove(event) end)
    self.Root.TouchUp:Connect(function(event) self:OnPointerUp(event) end)
    self.Root.InputCancelled:Connect(function(event)
        if self:IsActiveDrag(event) and (event.ButtonName == nil or event.ButtonName == 'Left') then
            self.Drag = nil
        end
    end)

    self.Root.PointerWheel:Connect(function(event)
        if event.DeltaY ~= 0 then
            self:StepBy(-math.sign(event.DeltaY))
        end
    end)
    self.Root.KeyDown:Connect(function(event) self:OnArrowKeyPressed(event) end)
    self.Root.KeyRepeated:Connect(function(event) self:OnArrowKeyPressed(event) end)
    self.Root.GamepadButtonDown:Connect(function(event)
        if event.ButtonName == 'dpleft' then
            self:StepBy(-1)
        elseif event.ButtonName == 'dpright' then
            self:StepBy(1)
        end
    end)

    return setmetatable({}, {
        __index = function(_, key)
            return self.Values[key] or properties[key]
        end,
        __newindex = function(_, key, value) self:SetProperty(key, value) end,
        __metatable = false,
    })
end

function Slider:CreateArrowButton(source, column, padding)
    local cell = Layout.Cell(self.Fields, padding)
    cell.GridColumn = column

    local button = Box.new(cell)
    local face = Layout.Cell(button, UI.Insets.new(2, 2, 2, 2))

    Image.new(face, source, fill)
end

function Slider:Destroy()
    if self.Destroyed then
        return
    end

    self.Destroyed = true
    self.Changes:Destroy()
    self.Root:Destroy()
end

function Slider:GetRange()
    return self.Values.Maximum - self.Values.Minimum
end

function Slider:GetValueFraction()
    return (self.Values.Value - self.Values.Minimum) / self:GetRange()
end

function Slider:UpdateThumb()
    local position = self:GetValueFraction()
    self.Thumb.Position = LayoutVector.new(position, -math.round(position * thumbWidth), 0, 0)
end

function Slider:SetSliderValue(value)
    value = math.clamp(value, self.Values.Minimum, self.Values.Maximum)

    if self.Values.Step > 0 and value > self.Values.Minimum and value < self.Values.Maximum then
        local steps = (value - self.Values.Minimum) / self.Values.Step

        if steps < math.huge then
            value = math.min(self.Values.Maximum, self.Values.Minimum + math.round(steps) * self.Values.Step)
        end
    end

    if value == self.Values.Value then
        return
    end

    self.Values.Value = value
    self:UpdateThumb()

    self.Changes:Fire(value)
end

function Slider:StepBy(direction)
    local amount = if self.Values.Step > 0 then self.Values.Step else self:GetRange() / 100

    self:SetSliderValue(self.Values.Value + direction * amount)
end

function Slider:GetThumbTravelDistance()
    return math.max(0, self.TrackInterior.AbsoluteSize.X - thumbWidth)
end

function Slider:MoveThumb(x, offset)
    local distance = self:GetThumbTravelDistance()

    if distance > 0 then
        local position = math.clamp((x - side - thinBorderWidth - offset) / distance, 0, 1)
        self:SetSliderValue(self.Values.Minimum + position * self:GetRange())
    end
end

function Slider:OnPointerDown(event)
    if self.Drag then
        return
    end

    SoundService.playSound('Menu Click')
    self.Root:Focus()

    local x = event.LocalX
    local width = self.Root.AbsoluteSize.X
    local canStep = self.TrackInterior.AbsoluteSize.X >= thumbWidth

    if x < side and canStep then
        self:StepBy(-1)
    elseif x >= width - side and canStep then
        self:StepBy(1)
    else
        local left = self.Thumb.AbsolutePosition.X - self.Root.AbsolutePosition.X
        local onThumb = x >= left and x < left + thumbWidth

        local offset = if onThumb then x - left else thumbWidth / 2

        self.Drag = {Device = event.Device, Id = event.DeviceId, Finger = event.FingerId, Offset = offset}

        if not onThumb then
            self:MoveThumb(x, offset)
        end
    end
end

function Slider:IsActiveDrag(event)
    return self.Drag and event.Device == self.Drag.Device and event.DeviceId == self.Drag.Id and event.FingerId == self.Drag.Finger
end

function Slider:OnPointerMove(event)
    if self:IsActiveDrag(event) then
        self:MoveThumb(event.LocalX, self.Drag.Offset)
    end
end

function Slider:OnPointerUp(event)
    if self:IsActiveDrag(event) then
        local offset = self.Drag.Offset
        self.Drag = nil
        self:MoveThumb(event.LocalX, offset)
    end
end

function Slider:OnArrowKeyPressed(event)
    if event.ScanCodeName == 'Left' then
        self:StepBy(-1)
    elseif event.ScanCodeName == 'Right' then
        self:StepBy(1)
    end
end

function Slider:SetProperty(key, value)
    assert(not self.Destroyed, 'Slider was destroyed')
    assert(self.Values[key] ~= nil, 'Unknown or read-only slider property ' .. tostring(key))
    assert(type(value) == 'number' and math.abs(value) < math.huge, 'Slider values must be finite')

    if key == 'Step' then
        assert(value >= 0, 'Slider step must be nonnegative')
    elseif key == 'Minimum' then
        assert(value < self.Values.Maximum and self.Values.Maximum - value < math.huge, 'Invalid slider minimum')
    elseif key == 'Maximum' then
        assert(value > self.Values.Minimum and value - self.Values.Minimum < math.huge, 'Invalid slider maximum')
    end

    self.Values[key] = value
    self.Values.Value = math.clamp(self.Values.Value, self.Values.Minimum, self.Values.Maximum)

    self:UpdateThumb()
end

return table.freeze({new = Slider.new})
