local UI = Numidium.UI
local Translate = Numidium.Services.L10NService.GetContext('Interface')
local LayoutVector = UI.LayoutVector
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')

local Feedback = {}
Feedback.__index = Feedback

local function CreateLine(parent)
    local line = Controls.CreateLabel(parent, '')
    line.Size = LayoutVector.new(0, 0, 0, 18)
    line.FitWidthToContent = true

    return line
end

function Feedback.new(parent)
    local self = setmetatable({}, Feedback)

    self.Icon = Image.new(UI.Root, '', LayoutVector.new(0, 32, 0, 32))
    self.Icon.Name = 'DragIcon'
    self.Icon.ZIndex = 41
    self.Icon.Visible = false

    self.Tooltip = UI.Morrowind.Tooltip.new(parent)
    self.Tooltip.Root.Name = 'ItemTooltip'
    self.Tooltip.Root.ZIndex = 40

    self.Rows = Layout.Column(self.Tooltip.Content, 0, UI.Insets.new(6, 4, 6, 4))
    self.Rows.Size = LayoutVector.new(0, 0, 0, 0)
    self.Rows.FlexAlignItems = Numidium.Enum.Alignment.Center
    self.Rows.FitWidthToContent = true
    self.Rows.FitHeightToContent = true

    self.Title = CreateLine(self.Rows)
    self.Title.TextColor = Numidium.Colors:FromHex('#efdbb7')
    self.Weight = CreateLine(self.Rows)
    self.Value = CreateLine(self.Rows)
    self.Status = CreateLine(self.Rows)

    return self
end

function Feedback:FitTooltip()
    local size = self.Rows.AbsoluteSize
    self.Tooltip.Root.Size = LayoutVector.new(0, size.X + 4, 0, size.Y + 4)
end

function Feedback:ShowItem(item, info, anchor)
    local changed = item ~= self.Item or anchor ~= self.Anchor or self.ErrorTime ~= nil

    self.Anchor = anchor
    self.ErrorTime = nil
    self.Item = item

    if not item or self.Icon.Visible then
        self.Tooltip:Hide()
        return
    end

    if not changed and self.Revision == item.Revision then
        return
    end

    self.Revision = item.Revision

    self.Title.Text = item.Name .. (if item.Count > 1 then ' (' .. item.Count .. ')' else '')
    self.Weight.Visible = true
    self.Weight.Text = string.format('%s: %g', Translate('Weight'), item.Weight)
    self.Value.Visible = true
    self.Value.Text = Translate('Value') .. ': ' .. info.Value

    local status = {}

    if item.Condition >= 0 then
        table.insert(status, Translate('Condition') .. ': ' .. item.Condition)
    end

    if item.Charge >= 0 then
        table.insert(status, Translate('Charge') .. ': ' .. math.floor(item.Charge))
    end

    if item.Soul ~= '' then
        table.insert(status, item.Soul)
    end

    self.Status.Visible = #status > 0
    self.Status.Text = table.concat(status, '   ')
    self:FitTooltip()

    if changed then
        self.Tooltip:Show(anchor)
    end
end

function Feedback:ShowError()
    self.Anchor = nil
    self.Item = nil
    self.ErrorTime = 2
    self.Title.Text = Translate('InventoryActionRejected')
    self.Weight.Visible = false
    self.Value.Visible = false
    self.Status.Visible = false
    self:FitTooltip()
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

    if self.Item and not self.Item.IsValid then
        self:ShowItem(nil)
    end

    if self.Icon.Visible then
        local x, y = Numidium.Services.UIService:GetPointerPosition()
        self.Icon.Position = LayoutVector.new(0, x - 16, 0, y - 16)
    end
end

function Feedback:Drag(icon)
    self.Icon.Visible = icon ~= nil
    self.Icon.Source = icon
    self:ShowItem(nil)
end

return table.freeze({new = Feedback.new})
