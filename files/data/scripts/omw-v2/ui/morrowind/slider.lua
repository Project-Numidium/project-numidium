local UI = OpenMW.UI
local GridTrack = UI.GridTrack
local LayoutVector = UI.LayoutVector
local Fill = LayoutVector.new(1, 0, 1, 0)
local SoundService = OpenMW.Services.SoundService
local ThinBorderWidth = 2
local Layout = require('scripts.omw-v2.ui.layout')
local Signal = require('scripts.omw-v2.signal')
local Image = require('scripts.omw-v2.ui.morrowind.image')
local Box = require('scripts.omw-v2.ui.morrowind.box')
local Textures = require('scripts.omw-v2.ui.morrowind.textures')

local Side = 18
local ThumbWidth = 30
local Paths = Textures.ScrollTextures.Horizontal

local Slider = {}
Slider.__index = Slider

function Slider.new()
    local self = setmetatable({}, Slider)
    self.Root = UI.Frame.new()
    self.Root.Size = LayoutVector.new(0, 160, 0, 18)
    self.Root.Selectable = true

    self.Fields = Layout.Grid(self.Root,
        {GridTrack.Pixels(Side), GridTrack.Fraction(1), GridTrack.Pixels(Side)},
        {GridTrack.Fraction(1)})
    self:CreateArrowButton(Paths.Back, 1, UI.Insets.new(0, 0, 4, 0))
    local Track = Box.new(self.Fields)
    Track.GridColumn = 2
    self.TrackInterior = UI.Frame.new()
    self.TrackInterior.Name = 'TrackInterior'
    self.TrackInterior.Parent = Layout.Cell(Track,
        UI.Insets.new(ThinBorderWidth, ThinBorderWidth, ThinBorderWidth, ThinBorderWidth))
    self:CreateArrowButton(Paths.Forward, 3, UI.Insets.new(4, 0, 0, 0))
    self.Thumb = Image.new(self.TrackInterior, Paths.Thumb, LayoutVector.new(0, ThumbWidth, 1, 0))
    self.Thumb.Name = 'Thumb'

    self.Values = {Minimum = 0, Maximum = 1, Step = 0.01, Value = 0}
    self.Changes = Signal.new()
    self.Destroyed = false

    local Properties = {
        Root = self.Root,
        Focus = function() self.Root:Focus() end,
        Destroy = function() self:Destroy() end,
        ValueChanged = self.Changes.Event,
    }

    self.Root.PointerDown:Connect(function(Event)
        if Event.ButtonName == 'Left' then self:OnPointerDown(Event) end
    end)
    self.Root.PointerMove:Connect(function(Event) self:OnPointerMove(Event) end)
    self.Root.PointerUp:Connect(function(Event)
        if Event.ButtonName == 'Left' then self:OnPointerUp(Event) end
    end)
    self.Root.TouchDown:Connect(function(Event) self:OnPointerDown(Event) end)
    self.Root.TouchMove:Connect(function(Event) self:OnPointerMove(Event) end)
    self.Root.TouchUp:Connect(function(Event) self:OnPointerUp(Event) end)
    self.Root.InputCancelled:Connect(function(Event)
        if self:IsActiveDrag(Event) and (Event.ButtonName == nil or Event.ButtonName == 'Left') then self.Drag = nil end
    end)
    self.Root.PointerWheel:Connect(function(Event)
        if Event.DeltaY ~= 0 then self:StepBy(-math.sign(Event.DeltaY)) end
    end)
    self.Root.KeyDown:Connect(function(Event) self:OnArrowKeyPressed(Event) end)
    self.Root.KeyRepeated:Connect(function(Event) self:OnArrowKeyPressed(Event) end)
    self.Root.GamepadButtonDown:Connect(function(Event)
        if Event.ButtonName == 'dpleft' then
            self:StepBy(-1)
        elseif Event.ButtonName == 'dpright' then
            self:StepBy(1)
        end
    end)

    return setmetatable({}, {
        __index = function(_, Key)
            return self.Values[Key] or Properties[Key]
        end,
        __newindex = function(_, Key, Value) self:SetProperty(Key, Value) end,
        __metatable = false,
    })
end

function Slider:CreateArrowButton(Source, Column, Padding)
    local Cell = Layout.Cell(self.Fields, Padding)
    Cell.GridColumn = Column
    local Button = Box.new(Cell)
    local Face = Layout.Cell(Button, UI.Insets.new(2, 2, 2, 2))
    Image.new(Face, Source, Fill)
end

function Slider:Destroy()
    if self.Destroyed then return end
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
    local Position = self:GetValueFraction()
    self.Thumb.Position = LayoutVector.new(Position, -math.round(Position * ThumbWidth), 0, 0)
end

function Slider:SetSliderValue(Value)
    Value = math.clamp(Value, self.Values.Minimum, self.Values.Maximum)
    if self.Values.Step > 0 and Value > self.Values.Minimum and Value < self.Values.Maximum then
        local Steps = (Value - self.Values.Minimum) / self.Values.Step
        if Steps < math.huge then
            Value = math.min(self.Values.Maximum, self.Values.Minimum + math.round(Steps) * self.Values.Step)
        end
    end
    if Value == self.Values.Value then return end
    self.Values.Value = Value
    self:UpdateThumb()

    self.Changes:Fire(Value)
end

function Slider:StepBy(Direction)
    local Amount = if self.Values.Step > 0 then self.Values.Step else self:GetRange() / 100
    self:SetSliderValue(self.Values.Value + Direction * Amount)
end

function Slider:GetThumbTravelDistance()
    return math.max(0, self.TrackInterior.AbsoluteSize.X - ThumbWidth)
end

function Slider:MoveThumb(X, Offset)
    local Distance = self:GetThumbTravelDistance()
    if Distance > 0 then
        local Position = math.clamp((X - Side - ThinBorderWidth - Offset) / Distance, 0, 1)
        self:SetSliderValue(self.Values.Minimum + Position * self:GetRange())
    end
end

function Slider:OnPointerDown(Event)
    if self.Drag then return end
    SoundService.playSound('Menu Click')
    self.Root:Focus()
    local X = Event.LocalX
    local Width = self.Root.AbsoluteSize.X
    local CanStep = self.TrackInterior.AbsoluteSize.X >= ThumbWidth
    if X < Side and CanStep then
        self:StepBy(-1)
    elseif X >= Width - Side and CanStep then
        self:StepBy(1)
    else
        local Left = self.Thumb.AbsolutePosition.X - self.Root.AbsolutePosition.X
        local OnThumb = X >= Left and X < Left + ThumbWidth
        local Offset = if OnThumb then X - Left else ThumbWidth / 2
        self.Drag = {Device = Event.Device, Id = Event.DeviceId, Finger = Event.FingerId, Offset = Offset}
        if not OnThumb then self:MoveThumb(X, Offset) end
    end
end

function Slider:IsActiveDrag(Event)
    return self.Drag and Event.Device == self.Drag.Device and Event.DeviceId == self.Drag.Id and Event.FingerId == self.Drag.Finger
end

function Slider:OnPointerMove(Event)
    if self:IsActiveDrag(Event) then self:MoveThumb(Event.LocalX, self.Drag.Offset) end
end

function Slider:OnPointerUp(Event)
    if self:IsActiveDrag(Event) then
        local Offset = self.Drag.Offset
        self.Drag = nil
        self:MoveThumb(Event.LocalX, Offset)
    end
end

function Slider:OnArrowKeyPressed(Event)
    if Event.ScanCodeName == 'Left' then
        self:StepBy(-1)
    elseif Event.ScanCodeName == 'Right' then
        self:StepBy(1)
    end
end

function Slider:SetProperty(Key, Value)
    assert(not self.Destroyed, 'Slider was destroyed')
    assert(self.Values[Key] ~= nil, 'Unknown or read-only slider property ' .. tostring(Key))
    assert(type(Value) == 'number' and math.abs(Value) < math.huge, 'Slider values must be finite')
    if Key == 'Step' then
        assert(Value >= 0, 'Slider step must be nonnegative')
    elseif Key == 'Minimum' then
        assert(Value < self.Values.Maximum and self.Values.Maximum - Value < math.huge, 'Invalid slider minimum')
    elseif Key == 'Maximum' then
        assert(Value > self.Values.Minimum and Value - self.Values.Minimum < math.huge, 'Invalid slider maximum')
    end
    self.Values[Key] = Value
    self.Values.Value = math.clamp(self.Values.Value, self.Values.Minimum, self.Values.Maximum)
    self:UpdateThumb()
end

return table.freeze({new = Slider.new})
