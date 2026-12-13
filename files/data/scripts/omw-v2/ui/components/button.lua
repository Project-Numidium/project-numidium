local UI = OpenMW.UI
local Signal = require('scripts.omw-v2.signal')

local Button = {}
Button.__index = Button

function Button.new()
    local self = setmetatable({}, Button)
    self.Root = UI.Frame.new()
    self.Root.Selectable = true
    self.Hovered = false
    self.Focused = false
    self.Selected = false
    self.Pressed = false

    self.Activation = Signal.new()
    self.Changes = Signal.new()
    self.Activated = self.Activation.Event
    self.StateChanged = self.Changes.Event

    -- The public themed controls use dot calls for these setters.
    self.SetEnabled = function(Enabled)
        self:UpdateEnabled(Enabled)
    end
    self.SetSelected = function(Selected)
        self.Selected = Selected
        self:UpdateState()
    end

    self:ConnectEvents()
    return self
end

function Button:UpdateState()
    self.Pressed = (self.PointerId ~= nil and self.Hovered)
        or self.Touch ~= nil or self.Key ~= nil or self.ControllerId ~= nil
    self.Changes:Fire(self)
end

function Button:UpdateEnabled(Enabled)
    self.Root.Enabled = Enabled
    if not Enabled then
        self.PointerId = nil
        self.Touch = nil
        self.Key = nil
        self.ControllerId = nil
        self.Hovered = false
    end
    self:UpdateState()
end

function Button:FireActivated(Event)
    local Widget = self.Root
    while Widget do
        if not Widget.Enabled or not Widget.Visible then return end
        Widget = Widget.Parent
    end
    self.Activation:Fire(Event)
end

function Button:OnPointerDown(Event)
    if Event.ButtonName ~= 'Left' or self.PointerId ~= nil then return end
    self.PointerId = Event.DeviceId
    self.Root:Focus()
    self:UpdateState()
end

function Button:OnPointerUp(Event)
    if Event.ButtonName ~= 'Left' or self.PointerId ~= Event.DeviceId then return end
    self.PointerId = nil
    self:UpdateState()
    if self.Hovered then self:FireActivated(Event) end
end

function Button:EndTouch(Event)
    if self.Touch and self.Touch.DeviceId == Event.DeviceId and self.Touch.FingerId == Event.FingerId then
        self.Touch = nil
        self:UpdateState()
    end
end

function Button:OnKeyDown(Event)
    local Key = Event.ScanCodeName
    if self.Key or (Key ~= 'Return' and Key ~= 'Keypad Enter' and Key ~= 'Space') then return end
    self.Key = Key
    self:UpdateState()
    self:FireActivated(Event)
end

function Button:OnGamepadButtonDown(Event)
    if Event.ButtonName ~= 'a' or self.ControllerId ~= nil then return end
    self.ControllerId = Event.DeviceId
    self:UpdateState()
    self:FireActivated(Event)
end

function Button:ConnectEvents()
    local Root = self.Root
    Root.PointerEnter:Connect(function()
        self.Hovered = true
        self:UpdateState()
    end)
    Root.PointerLeave:Connect(function()
        self.Hovered = false
        self:UpdateState()
    end)
    Root.SelectionGained:Connect(function()
        self.Focused = true
        self:UpdateState()
    end)
    Root.SelectionLost:Connect(function()
        self.Focused = false
        self.Key = nil
        self.ControllerId = nil
        self:UpdateState()
    end)
    Root.PointerDown:Connect(function(Event) self:OnPointerDown(Event) end)
    Root.PointerUp:Connect(function(Event) self:OnPointerUp(Event) end)
    Root.TouchDown:Connect(function(Event)
        self.Touch = Event
        Root:Focus()
        self:UpdateState()
    end)
    Root.TouchUp:Connect(function(Event) self:EndTouch(Event) end)
    Root.TouchTap:Connect(function(Event) self:FireActivated(Event) end)
    Root.InputCancelled:Connect(function(Event)
        if Event.ButtonName == 'Left' and self.PointerId == Event.DeviceId then
            self.PointerId = nil
            self:UpdateState()
        end
        self:EndTouch(Event)
    end)
    Root.KeyDown:Connect(function(Event) self:OnKeyDown(Event) end)
    Root.KeyUp:Connect(function(Event)
        if self.Key == Event.ScanCodeName then
            self.Key = nil
            self:UpdateState()
        end
    end)
    Root.GamepadButtonDown:Connect(function(Event) self:OnGamepadButtonDown(Event) end)
    Root.GamepadButtonUp:Connect(function(Event)
        if Event.ButtonName == 'a' and self.ControllerId == Event.DeviceId then
            self.ControllerId = nil
            self:UpdateState()
        end
    end)
end

return table.freeze(Button)
