local UI = Numidium.UI
local MW = UI.Morrowind
local Services = Numidium.Services
local Alignment = Numidium.Enum.Alignment
local Size = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local ItemList = require('scripts.numidium-v2.morrowind.ui.inventory.item_list')

local ItemPicker = {}
ItemPicker.__index = ItemPicker

local function Caption(key, fallback)
    return Services.L10NService:GetGameString(key, fallback)
end

local function Panel(parent)
    local box = MW.Box.new(parent, Size.new(1, 0, 0, 0))
    box.FlexGrow = 1
    return Layout.Cell(box, UI.Insets.new(4, 4, 4, 4))
end

function ItemPicker.new(modal, inventory, tooltip, inspect)
    local self = setmetatable({}, ItemPicker)
    self.Modal = modal
    self.Inventory = inventory
    self.Tooltip = tooltip
    self.Picker = MW.MessageModal.new(self.Modal.Root, {
        Width = 380, Height = 288, Opaque = true, DimBackground = false, Background = self.Modal.Panel,
    })

    local body = Layout.Column(self.Picker.Content, 6, UI.Insets.new(8, 8, 8, 8))
    self.Caption = Controls.CreateLabel(body, '')
    self.Caption.TextAlignH = Alignment.Start
    self.List = ItemList.new()
    self.List.Root.Parent = Panel(body)
    self.List.Activated.Event:Connect(function(item)
        if self.Available and item and item.IsValid then
            self:Close()
            self.Select(item)
        end
    end)
    self.List.Highlighted.Event:Connect(function(item, active, anchor)
        if active and self.Available then
            self.Tooltip:ShowAfterDelay(anchor, function() inspect(item) end)
        else
            self.Tooltip:Hide()
        end
    end)

    local row = Layout.Row(body)
    row.Size = Size.new(1, 0, 0, 24)
    local spacer = UI.Frame.new()
    spacer.FlexGrow = 1
    spacer.Parent = row
    self.PickerCancel = Controls.CreateButton(row, Caption('sCancel', 'Cancel'))
    self.List.TabExit = self.PickerCancel.Root
    self.PickerCancel.Activated:Connect(function() self:Close() end)
    self.PickerCancel.Root.KeyDown:Connect(function(event)
        local count = #self.List.Items

        if count > 0 and (event.ScanCodeName == 'Tab' or event.ScanCodeName == 'Up') then
            local last = event.Shift or event.ScanCodeName == 'Up'
            self.List.Slots[if last then count else 1].Root:Focus()
        end
    end)
    Services.RunService.PreRender:Connect(function() self:Update() end, self.Picker.Root)
    return self
end

function ItemPicker:Open(title, restore, filter, selectItem)
    self.Caption.Text = title
    self.Filter = filter
    self.Select = selectItem
    self.Tooltip:Hide()
    self.FocusPicker = true
    self.Picker.Open(nil, restore)
end

function ItemPicker:IsOpen()
    return self.Picker.Root.Visible
end

function ItemPicker:Update()
    if not self.Picker.Root.Visible then
        return
    end

    if not self.Available or self.List.Revision ~= self.Inventory.Revision then
        self.Available = {Items = {}, Counts = {}, Pending = {}}

        for _, item in self.Inventory:GetItems() do
            if self.Filter(item) then
                table.insert(self.Available.Items, item)
                self.Available.Counts[item] = item.Count
            end
        end
    end

    self.List:Update(self.Inventory, self.Available)

    if self.FocusPicker and self.List.Width then
        self.FocusPicker = false

        if #self.List.Items > 0 then
            self.List:FocusFirst()
        else
            self.PickerCancel.Root:Focus()
        end
    end
end

function ItemPicker:Close()
    self.Available = nil
    self.Tooltip:Hide()
    self.Picker.Close()
end

return table.freeze(ItemPicker)
