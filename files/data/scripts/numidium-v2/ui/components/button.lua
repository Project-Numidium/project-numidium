local UI = Numidium.UI
local Signal = require('scripts.numidium-v2.signal')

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
    self.SetEnabled = function(enabled)
        self:UpdateEnabled(enabled)
    end

    self.SetSelected = function(selected)
        self.Selected = selected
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

function Button:UpdateEnabled(enabled)
    self.Root.Enabled = enabled

    if not enabled then
        self.PointerId = nil
        self.Touch = nil
        self.Key = nil
        self.ControllerId = nil
        self.Hovered = false
    end

    self:UpdateState()
end

function Button:FireActivated(event)
    local widget = self.Root

    while widget do
        if not widget.Enabled or not widget.Visible then
            return
        end

        widget = widget.Parent
    end

    self.Activation:Fire(event)
end

function Button:OnPointerDown(event)
    if event.ButtonName ~= 'Left' or self.PointerId ~= nil then
        return
    end

    self.PointerId = event.DeviceId
    self.Root:Focus()
    self:UpdateState()
end

function Button:OnPointerUp(event)
    if event.ButtonName ~= 'Left' or self.PointerId ~= event.DeviceId then
        return
    end

    self.PointerId = nil
    self:UpdateState()

    if self.Hovered then
        self:FireActivated(event)
    end
end

function Button:EndTouch(event)
    if self.Touch and self.Touch.DeviceId == event.DeviceId and self.Touch.FingerId == event.FingerId then
        self.Touch = nil
        self:UpdateState()
    end
end

function Button:OnKeyDown(event)
    local key = event.ScanCodeName

    if self.Key or (key ~= 'Return' and key ~= 'Keypad Enter' and key ~= 'Space') then
        return
    end

    self.Key = key
    self:UpdateState()
    self:FireActivated(event)
end

function Button:OnGamepadButtonDown(event)
    if event.ButtonName ~= 'a' or self.ControllerId ~= nil then
        return
    end

    self.ControllerId = event.DeviceId
    self:UpdateState()
    self:FireActivated(event)
end

function Button:ConnectEvents()
    local root = self.Root

    root.PointerEnter:Connect(function()
        self.Hovered = true
        self:UpdateState()
    end)

    root.PointerLeave:Connect(function()
        self.Hovered = false
        self:UpdateState()
    end)

    root.SelectionGained:Connect(function()
        self.Focused = true
        self:UpdateState()
    end)

    root.SelectionLost:Connect(function()
        self.Focused = false
        self.Key = nil
        self.ControllerId = nil

        self:UpdateState()
    end)
    root.PointerDown:Connect(function(event) self:OnPointerDown(event) end)
    root.PointerUp:Connect(function(event) self:OnPointerUp(event) end)
    root.TouchDown:Connect(function(event)
        self.Touch = event
        root:Focus()
        self:UpdateState()
    end)
    root.TouchUp:Connect(function(event) self:EndTouch(event) end)
    root.TouchTap:Connect(function(event) self:FireActivated(event) end)
    root.InputCancelled:Connect(function(event)
        if event.ButtonName == 'Left' and self.PointerId == event.DeviceId then
            self.PointerId = nil
            self:UpdateState()
        end

        self:EndTouch(event)
    end)
    root.KeyDown:Connect(function(event) self:OnKeyDown(event) end)
    root.KeyUp:Connect(function(event)
        if self.Key == event.ScanCodeName then
            self.Key = nil
            self:UpdateState()
        end
    end)
    root.GamepadButtonDown:Connect(function(event) self:OnGamepadButtonDown(event) end)
    root.GamepadButtonUp:Connect(function(event)
        if event.ButtonName == 'a' and self.ControllerId == event.DeviceId then
            self.ControllerId = nil
            self:UpdateState()
        end
    end)
end

return table.freeze(Button)
