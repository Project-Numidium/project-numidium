local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Services = Numidium.Services
local interfaceSettings = Services.SettingsService.Interface
local MessageBox = require('scripts.numidium-v2.morrowind.ui.components.message_box')

local Tooltip = {}
Tooltip.__index = Tooltip

function Tooltip.new(parent)
    local self = setmetatable({}, Tooltip)
    local box = MessageBox.new(false, true)

    self.Background = box.Background
    self.Content = box.Content
    self.Root = box.Root
    self.Root.Name = 'Tooltip'
    self.Root.Overlay = true
    self.Root.ZIndex = 62
    self.Root.Visible = false
    self.Root.Parent = parent or UI.Root

    Services.RunService.PreRender:Connect(function(dt) self:Update(dt) end, self.Root)
    Services.UserInputService.FocusLost:Connect(function() self:Hide() end, self.Root)

    return self
end

function Tooltip:Bind(widget, populate)
    widget.PointerEnter:Connect(function()
        self:ShowAfterDelay(nil, populate)
        self.Hovered = widget
    end, self.Root)

    widget.PointerLeave:Connect(function()
        if self.Hovered == widget then
            self:Hide()
        end
    end, self.Root)
end

function Tooltip:ShowAfterDelay(anchor, populate)
    self:Show(anchor)
    self.Populate = populate
end

function Tooltip:Show(anchor, immediate)
    self:Hide()
    self.Anchor = anchor
    self.Elapsed = 0

    if immediate then
        self.Root:BringToFront()
        self.Root.Visible = true
        self:FollowPointer()
    end
end

function Tooltip:Hide()
    if self.Root.Visible then
        self.Root.Visible = false
    end

    self.Elapsed = nil
    self.Hovered = nil
    self.Populate = nil
    self.Anchor = nil
end

function Tooltip:Update(dt)
    if not self.Elapsed then
        return
    end

    if not self.Root.Visible then
        self.Elapsed += dt

        if self.Elapsed < interfaceSettings.TooltipDelay then
            return
        end

        if self.Populate then
            local populate = self.Populate
            self.Populate = nil
            populate(self.Content)

            -- The hovered slot may have been cleared during the delay.
            if not self.Elapsed then
                return
            end
        end

        self.Root:BringToFront()
        self.Root.Visible = true
    end

    self:FollowPointer()
end

function Tooltip:FollowPointer()
    if self.Anchor then
        local position = self.Anchor.AbsolutePosition
        local size = self.Anchor.AbsoluteSize

        self:Move(position.X + size.X / 2, position.Y + size.Y)
    else
        self:Move(Services.UIService:GetPointerPosition())
    end
end

-- The world target is projected by the same camera used for activation.
function Tooltip:PlaceAbove(top)
    local width, height = UI.GetViewportSize()
    local size = self.Root.AbsoluteSize
    local x = math.max(0, math.round((width - size.X) / 2))
    local y = math.clamp(math.round(top * height - size.Y - 20), 0, math.max(0, height - size.Y))

    if x ~= self.OffsetX or y ~= self.OffsetY then
        self.Root.Position = LayoutVector.new(0, x, 0, y)
        self.OffsetX, self.OffsetY = x, y
    end

    if not self.Root.Visible then
        self.Root:BringToFront()
        self.Root.Visible = true
    end
end

function Tooltip:Move(x, y)
    local width, height = UI.GetViewportSize()
    local size = self.Root.AbsoluteSize
    local origin = self.Root.Parent.AbsolutePosition

    local left = math.clamp(x - size.X / 2, 0, math.max(0, width - size.X))
    local top = if y + 24 + size.Y <= height then y + 24 else math.max(0, y - 8 - size.Y)

    local offsetX = math.round(left - origin.X)
    local offsetY = math.round(top - origin.Y)

    if offsetX ~= self.OffsetX or offsetY ~= self.OffsetY then
        self.Root.Position = LayoutVector.new(0, offsetX, 0, offsetY)
        self.OffsetX, self.OffsetY = offsetX, offsetY
    end
end

return table.freeze(Tooltip)
