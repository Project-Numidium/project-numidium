local UI = Numidium.UI
local Services = Numidium.Services
local gameplay = Services.SettingsService.Gameplay
local Ownership = require('scripts.numidium-v2.morrowind.ownership')
local Translate = Numidium.Services.L10NService.GetContext('Interface')
local LayoutVector = UI.LayoutVector
local View = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')

local Feedback = {}
Feedback.__index = Feedback

local function CreateCountLabel(icon, offset)
    local label = UI.Morrowind.Label.new(icon, '', LayoutVector.new(1, 0, 0, 18))
    label.Position = LayoutVector.new(0, offset, 1, -18 + offset)
    label.TextAlignH = Numidium.Enum.Alignment.End
    label.TextAlignV = Numidium.Enum.Alignment.End
    return label
end

function Feedback.new()
    local self = setmetatable({}, Feedback)

    -- Keep pointer feedback outside the stack of independently raised inventory windows.
    self.Layer = UI.Frame.new()
    self.Layer.Name = 'InventoryFeedback'
    self.Layer.Overlay = true
    self.Layer.Size = LayoutVector.new(1, 0, 1, 0)
    self.Layer.Parent = UI.Root

    self.Icon = Image.new(self.Layer, '', LayoutVector.new(0, 32, 0, 32))
    self.Icon.Name = 'DragIcon'
    self.Icon.ZIndex = 41
    self.Icon.Visible = false

    self.CountShadow = CreateCountLabel(self.Icon, 1)
    self.CountShadow.TextColor = Numidium.Colors:FromHex('#000000')
    self.Count = CreateCountLabel(self.Icon, 0)

    self.Tooltip = UI.Morrowind.Tooltip.new(self.Layer)
    self.Tooltip.Root.Name = 'ItemTooltip'
    self.Tooltip.Root.ZIndex = 40

    self.View = View.new(self.Tooltip)
    self.Ownership = Ownership.new()
    self.Player = Services.PlayerService.LocalPlayer

    self.Player:GetPropertyChangedSignal('ViewerData'):Connect(function() self.Dirty = true end)
    gameplay:GetChangedSignal('HighlightOwnedItems'):Connect(function() self.Dirty = true end, self.Tooltip.Root)

    return self
end

function Feedback:WatchItem(item)
    if self.ItemConnection then
        self.ItemConnection:Disconnect()
        self.ItemConnection = nil
    end

    if self.SourceConnection then
        self.SourceConnection:Disconnect()
        self.SourceConnection = nil
    end

    self.Item = item
    self.InWorld = false
    self.Source = nil

    if not item then
        self.Dirty = false
        return
    end

    self.ItemConnection = item.Changed:Connect(function() self.Dirty = true end)

    local parent = item.Parent

    if parent and parent:IsA('Cell') then
        self.InWorld = true
        return
    end

    local holder = parent and parent.Parent

    if holder and holder:IsA('Container') then
        self.Source = holder
        self.SourceConnection = holder.Changed:Connect(function() self.Dirty = true end)
    end
end

function Feedback:ShowItem(item, anchor)
    local changed = item ~= self.Item or anchor ~= self.Anchor or self.ErrorTime ~= nil

    self.Anchor = anchor
    self.ErrorTime = nil

    if not changed and not self.Dirty then
        return
    end

    self:WatchItem(item)

    if not item or self.Icon.Visible then
        self.Tooltip:Hide()
        return
    end

    self.Dirty = false
    if changed then
        self.Tooltip:ShowAfterDelay(anchor, function() self:RenderItem() end)
    elseif self.Tooltip.Root.Visible then
        self:RenderItem()
    end
end

function Feedback:RenderItem()
    local item = self.Item

    if not item or not item.IsValid or self.Icon.Visible then
        self.Tooltip:Hide()
        return
    end

    self.FullHelp = Services.UIService:IsFullHelpEnabled()
    local highlight = gameplay.HighlightOwnedItems and (self.InWorld or self.Source ~= nil)
        and self.Ownership:WouldSteal(self.Player.Actor, item, self.Source)

    if not self.Tooltip.Root.Visible then
        self.Layer:BringToFront()
    end

    self.View:RenderItem(item, self.InWorld, highlight)
end

function Feedback:ShowError()
    self.Anchor = nil
    self:WatchItem(nil)
    self.ErrorTime = 2
    self.Layer:BringToFront()
    self.View:RenderMessage(Translate('InventoryActionRejected'))
    self.Tooltip:Show(nil, true)
end

function Feedback:Update(dt)
    if self.ErrorTime then
        self.ErrorTime -= dt

        if self.ErrorTime <= 0 then
            self.ErrorTime = nil
            self.Tooltip:Hide()
        end
    end

    if self.Item then
        if not self.Item.IsValid then
            self:ShowItem(nil)
        elseif self.Dirty then
            self:ShowItem(self.Item, self.Anchor)
        elseif self.Tooltip.Root.Visible and self.FullHelp ~= Services.UIService:IsFullHelpEnabled() then
            self:RenderItem()
        end
    end

    if self.Icon.Visible then
        local x, y = Numidium.Services.UIService:GetPointerPosition()
        self.Icon.Position = LayoutVector.new(0, x - 16, 0, y - 16)
    end
end

function Feedback:Drag(icon, count)
    if icon ~= self.DragIcon then
        self.DragIcon = icon
        self.Icon.Source = icon
        self.Icon.Visible = icon ~= nil

        if icon then
            self.Layer:BringToFront()
        end
    end

    local text = if count and count > 1 then tostring(count) else ''

    if self.Count.Text ~= text then
        self.CountShadow.Text = text
        self.Count.Text = text
    end

    self:ShowItem(nil)
end

return table.freeze({new = Feedback.new})
