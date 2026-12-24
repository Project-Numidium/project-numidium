local UI = Numidium.UI
local MW = UI.Morrowind
local Services = Numidium.Services
local Alignment = Numidium.Enum.Alignment
local Size = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local Button = require('scripts.numidium-v2.ui.components.button')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local StatBar = require('scripts.numidium-v2.morrowind.ui.components.stat_bar')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local ItemList = require('scripts.numidium-v2.morrowind.ui.inventory.item_list')
local ItemProperties = require('scripts.numidium-v2.morrowind.item_properties')
local Text = require('scripts.numidium-v2.morrowind.ui.conversation.text')
local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')
local TooltipView = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local rowHeight = 58
local iconSize = Size.new(0, 32, 0, 32)
local fill = Size.new(1, 0, 1, 0)
local red = Numidium.Colors:FromHex(StatBar.Vitals[1].Color)

local Repair = {}
Repair.__index = Repair

local function Caption(key, fallback)
    return Services.L10NService:GetGameString(key, fallback)
end

local function Panel(parent)
    local box = MW.Box.new(parent, Size.new(1, 0, 0, 0))
    box.FlexGrow = 1
    return Layout.Cell(box, UI.Insets.new(4, 4, 4, 4))
end

function Repair.new(inventory, submit)
    local self = setmetatable({}, Repair)
    self.Inventory = inventory
    self.Submit = submit
    self.Modal = MW.MessageModal.new(UI.Root, {
        Width = 330, Height = 385, DimBackground = false, ZIndex = 60,
    })
    self.Modal.Root.Name = 'Repair'
    self.Tooltip = MW.Tooltip.new(self.Modal.Root)
    self.View = TooltipView.new(self.Tooltip)

    local body = Layout.Column(self.Modal.Content, 6, UI.Insets.new(8, 6, 8, 8))
    local heading = Controls.CreateLabel(body, Caption('sRepairServiceTitle', 'Select item to repair'))
    heading.TextColor = Text.Normal
    self.Scroll = MW.ScrollPanel.new({WheelStep = rowHeight})
    self.Scroll.Root.Parent = Panel(body)
    self:CreateFooter(body)
    self:CreatePicker()

    Services.RunService.PreRender:Connect(function() self:UpdatePicker() end, self.Modal.Root)

    Services.SoundService.playSound('Item Repair Up')
    return self
end

function Repair:CreateFooter(body)
    local footer = Layout.Row(body, 5)
    footer.Size = Size.new(1, 0, 0, 44)
    footer.FlexAlignItems = Alignment.Center
    local button = Button.new()
    self.ToolButton = button.Root
    button.Root.Size = Size.new(0, 44, 0, 44)
    button.Root.Name = 'SelectTool'
    button.Root.Parent = footer
    local box = MW.Box.new(button.Root, fill)
    local highlight = Image.new(box, 'white', Size.new(1, -4, 1, -4))
    highlight.Position = Size.new(0, 2, 0, 2)
    highlight.Opacity = 0.12
    highlight.Visible = false
    self.Icon = Image.new(box, '', iconSize)
    self.Icon.Position = Size.new(0, 6, 0, 6)
    button.Activated:Connect(function() self:OpenPicker() end)
    self.Tooltip:Bind(button.Root, function() self:Inspect(self.Tool) end)

    local details = Layout.Column(footer)
    details.Size = Size.new(0, 0, 0, 40)
    details.FlexGrow = 1
    self.Uses = Controls.CreateLabel(details, '')
    self.Quality = Controls.CreateLabel(details, '')
    self.Uses.TextColor = Text.Normal
    self.Quality.TextColor = Text.Normal
    self.Uses.TextAlignH = Alignment.Start
    self.Quality.TextAlignH = Alignment.Start

    button.StateChanged:Connect(function(state)
        highlight.Visible = state.Focused or state.Hovered
        local color = if state.Focused or state.Hovered then Text.Heading else Text.Normal
        self.Uses.TextColor = color
        self.Quality.TextColor = color
    end)

    self.Close = Controls.CreateButton(footer, Caption('sCancel', 'Cancel'))
    self.Close.Root.MinWidth = 70
    self.Close.Activated:Connect(function() self:Cancel() end)
    self:Navigate(button.Root)
    self:Navigate(self.Close.Root)
end

function Repair:Inspect(item)
    if item and item.IsValid then
        self.View:RenderItem(item, false, false)
    else
        self.Tooltip:Hide()
    end
end

function Repair:CreatePicker()
    self.Picker = MW.MessageModal.new(self.Modal.Root, {
        Width = 380, Height = 288, Opaque = true, DimBackground = false, Background = self.Modal.Panel,
    })

    local body = Layout.Column(self.Picker.Content, 6, UI.Insets.new(8, 8, 8, 8))
    Controls.CreateLabel(body, Caption('sRepair', 'Repair')).TextAlignH = Alignment.Start
    self.List = ItemList.new()
    self.List.Root.Parent = Panel(body)
    self.List.Activated.Event:Connect(function(item)
        if self.Available and item and item.IsValid then
            self:ClosePicker()
            self:Send(3, item)
        end
    end)
    self.List.Highlighted.Event:Connect(function(item, active, anchor)
        if active and self.Available then
            self.Tooltip:ShowAfterDelay(anchor, function() self:Inspect(item) end)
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
    self.PickerCancel.Activated:Connect(function() self:ClosePicker() end)
    self.PickerCancel.Root.KeyDown:Connect(function(event)
        local count = #self.List.Items

        if count > 0 and (event.ScanCodeName == 'Tab' or event.ScanCodeName == 'Up') then
            local last = event.Shift or event.ScanCodeName == 'Up'
            self.List.Slots[if last then count else 1].Root:Focus()
        end
    end)
end

function Repair:OpenPicker()
    if self.Waiting or self.Picker.Root.Visible then
        return
    end

    self.Tooltip:Hide()
    self.FocusPicker = true
    self.Picker.Open(nil, self.ToolButton)
end

function Repair:UpdatePicker()
    if not self.Picker.Root.Visible then
        return
    end

    if not self.Available or self.List.Revision ~= self.Inventory.Revision then
        self.Available = {Items = {}, Counts = {}, Pending = {}}

        for _, item in self.Inventory:GetItems() do
            if item:IsA('Repair') and item.Condition > 0 then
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

function Repair:ClosePicker()
    self.Available = nil
    self.Tooltip:Hide()
    self.Picker.Close()
end

function Repair:Navigate(root)
    local function Move(event)
        local key = event.ScanCodeName or event.ButtonName
        local index = table.find(self.Buttons, root)

        if key == 'y' then
            self:OpenPicker()
        elseif key == 'Up' or key == 'dpup' or (key == 'Tab' and event.Shift) then
            self.Buttons[(index - 2) % #self.Buttons + 1]:Focus()
        elseif key == 'Down' or key == 'dpdown' or key == 'Tab' then
            self.Buttons[index % #self.Buttons + 1]:Focus()
        end
    end

    root.KeyDown:Connect(Move)
    root.GamepadButtonDown:Connect(Move)
end

function Repair:AddRow(item, index)
    local button = Button.new()
    local root = button.Root
    root.Name = item.Name
    root.Size = Size.new(1, 0, 0, rowHeight)
    root.Parent = self.Rows
    table.insert(self.Buttons, root)
    self:Navigate(root)
    self.Scroll.RevealOnFocus(root)

    local label = MW.Label.new(root, item.Name, Size.new(1, -8, 0, 18), Size.new(0, 8, 0, 0))
    label.TextAlignH = Alignment.Start
    label.TextColor = Text.Normal
    local icon = Image.new(root, self.List:GetInfo(item).Icon, iconSize)
    icon.Position = Size.new(0, 15, 0, 18)
    local bar = StatBar.new(red, Size.new(1, -100, 0, 20))
    bar.Root.Position = Size.new(0, 71, 0, 20)
    bar.Root.Parent = root
    bar:SetValue(item.Condition, item.Record.Health)

    button.StateChanged:Connect(function(state)
        label.TextColor = if state.Focused or state.Hovered then Text.Heading else Text.Normal
    end)
    self.Tooltip:Bind(root, function() self:Inspect(item) end)
    button.Activated:Connect(function()
        if not self.Tool then
            self:OpenPicker()
        elseif item.IsValid then
            self.NextFocus = index
            self:Send(2, item)
        end
    end)
end

function Repair:Send(index, item)
    if not self.Waiting then
        self.Tooltip:Hide()
        self.Waiting = self.Submit(index, if item then {item.Id} else nil)
    end
end

function Repair:Show(page)
    if self.Revision == page.Revision then
        return
    end

    self.Revision = page.Revision
    self.Waiting = false
    self.Tooltip:Hide()
    local data = page.Data
    local items = {}
    local _, offset = self.Scroll.GetPosition()
    self.Tool = nil

    for _, item in self.Inventory:GetItems() do
        if item.Id == data.Tool then
            self.Tool = item
        elseif item:IsA('Weapon') or item:IsA('Armor') then
            local current, maximum = ItemProperties.GetCondition(item)

            if current and current < maximum then
                table.insert(items, item)
            end
        end
    end

    self.Icon.Visible = self.Tool ~= nil
    self.Uses.Text = if self.Tool then Caption('sUses', 'Uses') .. ' ' .. self.Tool.Condition else ''
    self.Quality.Text = if self.Tool then Caption('sQuality', 'Quality') .. ' '
        .. string.format('%.3g', self.Tool.Record.Quality) else ''

    if self.Tool then
        self.Icon.Source = self.List:GetInfo(self.Tool).Icon
    end

    if self.Rows then
        self.Rows:Destroy()
    end

    self.Buttons = {}
    self.Rows = Layout.Column(self.Scroll.Content)
    table.sort(items, ItemList.SortItems)

    for index, item in items do
        self:AddRow(item, index)
    end

    self.Scroll.Content.Size = Size.new(1, 0, 0, #items * rowHeight)
    table.insert(self.Buttons, self.ToolButton)
    table.insert(self.Buttons, self.Close.Root)
    local focus = if self.Tool and #items > 0 then self.Buttons[math.min(self.NextFocus or 1, #items)]
        else self.ToolButton

    self.NextFocus = nil
    self.Modal.Open(focus)
    self.Scroll.SetPosition(0, offset)
    focus:Focus()

    if data.Result == 'Selected' then
        Services.SoundService.playSound('Item Repair Down')
    elseif data.Result then
        local messages = MessageStack.Get()
        messages.Root:BringToFront()

        if data.Result == 'Success' then
            Services.SoundService.playSound('Repair')
            messages:Show(Caption('sRepairSuccess', 'You repaired the item.'))
        else
            Services.SoundService.playSound('Repair Fail')
            messages:Show(Caption('sRepairFailed', 'Your repair failed.'))
        end

        if data.Broken then
            local message = Caption('sNotifyMessage51', '%s has been used up.')
            messages:Show((message:gsub('%%s', function() return data.Broken end)))

            if self.Tool then
                Services.SoundService.playSound('Item Repair Up')
            end
        end
    end
end

function Repair:Cancel()
    if self.Picker.Root.Visible then
        self:ClosePicker()
    else
        self:Send(1)
    end
end

function Repair:Destroy()
    self:ClosePicker()
    self.Modal.Close()
    self.Modal.Root:Destroy()
end

return table.freeze(Repair)
