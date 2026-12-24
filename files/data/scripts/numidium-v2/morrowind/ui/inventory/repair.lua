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
local ItemFrames = require('scripts.numidium-v2.morrowind.ui.components.textures').ItemFrames
local ItemPicker = require('scripts.numidium-v2.morrowind.ui.inventory.item_picker')
local Rules = require('scripts.numidium-v2.morrowind.magic_rules')
local Records = Numidium.Morrowind.Records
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

function Repair.new(inventory, submit, recharge)
    local self = setmetatable({}, Repair)
    self.Inventory = inventory
    self.Submit = submit
    self.Modal = MW.MessageModal.new(UI.Root, {
        Width = 330, Height = 385, DimBackground = false, ZIndex = 60,
    })
    self.Recharge = recharge
    self.Modal.Root.Name = if recharge then 'Recharge' else 'Repair'
    self.Tooltip = MW.Tooltip.new(self.Modal.Root)
    self.View = TooltipView.new(self.Tooltip)

    local body = Layout.Column(self.Modal.Content, 6, UI.Insets.new(8, 6, 8, 8))
    local title = if recharge then Caption('sRechargeEnchantment', 'Recharge Enchanted Item')
        else Caption('sRepairServiceTitle', 'Select item to repair')
    local heading = Controls.CreateLabel(body, title)
    heading.TextColor = Text.Normal
    self.Scroll = MW.ScrollPanel.new({WheelStep = rowHeight})
    self.Scroll.Root.Parent = Panel(body)
    self:CreateFooter(body)
    self.Picker = ItemPicker.new(self.Modal, inventory, self.Tooltip, function(item) self:Inspect(item) end)
    self.List = self.Picker.List

    if not recharge then
        Services.SoundService.playSound('Item Repair Up')
    end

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
    self.Quality.Visible = not self.Recharge
    details.FlexJustifyContent = Numidium.Enum.Justification.Center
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

function Repair:OpenPicker()
    if self.Waiting or self.Picker:IsOpen() then
        return
    end

    local title = if self.Recharge then Caption('sSoulGemsWithSouls', 'Filled Soul Gems') else Caption('sRepair', 'Repair')
    self.Picker:Open(title, self.ToolButton, function(item)
        if self.Recharge then
            return item:IsA('Miscellaneous') and Rules.SoulCharge(Records, item) > 0
        end

        return item:IsA('Repair') and item.Condition > 0
    end, function(item) self:Send(3, item) end)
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
    if self.Recharge then
        local background = UI.Frame.new()
        background.Position = Size.new(0, 10, 0, 15)
        background.Size = Size.new(0, 42, 0, 42)
        background.Parent = root
        Image.new(background, ItemFrames.Magic, Size.new(64 / 44, 0, 64 / 44, 0))
    end

    local icon = Image.new(root, self.List:GetInfo(item).Icon, iconSize)
    icon.Position = Size.new(0, 15, 0, if self.Recharge then 20 else 18)
    local bar = StatBar.new(red, Size.new(1, -100, 0, 20))
    bar.Root.Position = Size.new(0, 71, 0, 20)
    bar.Root.Parent = root
    if self.Recharge then
        bar:SetValue(math.floor(item.Charge), Rules.RechargeMaximum(Records, item))
    else
        bar:SetValue(item.Condition, item.Record.Health)
    end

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
        elseif self.Recharge then
            if Rules.RechargeMaximum(Records, item) then
                table.insert(items, item)
            end
        elseif item:IsA('Weapon') or item:IsA('Armor') then
            local current, maximum = ItemProperties.GetCondition(item)

            if current and current < maximum then
                table.insert(items, item)
            end
        end
    end

    self.Icon.Visible = self.Tool ~= nil
    self.Uses.Text = ''
    self.Quality.Text = ''

    if self.Tool then
        self.Icon.Source = self.List:GetInfo(self.Tool).Icon

        if self.Recharge then
            self.Uses.Text = Caption('sCharges', 'Charge:') .. ' ' .. Rules.SoulCharge(Records, self.Tool)
        else
            self.Uses.Text = Caption('sUses', 'Uses') .. ' ' .. self.Tool.Condition
            self.Quality.Text = Caption('sQuality', 'Quality') .. ' ' .. string.format('%.3g', self.Tool.Record.Quality)
        end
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
        Services.SoundService.playSound(if self.Recharge then 'Item Misc Down' else 'Item Repair Down')
    elseif data.Result then
        local messages = MessageStack.Get()
        messages.Root:BringToFront()

        if self.Recharge then
            Services.SoundService.playSound(if data.Result == 'Success' then 'Enchant Success' else 'Enchant Fail')
        elseif data.Result == 'Success' then
            Services.SoundService.playSound('Repair')
            messages:Show(Caption('sRepairSuccess', 'You repaired the item.'))
        else
            Services.SoundService.playSound('Repair Fail')
            messages:Show(Caption('sRepairFailed', 'Your repair failed.'))
        end

        if data.Broken then
            local message = Caption('sNotifyMessage51', '%s has been used up.')
            messages:Show((message:gsub('%%s', function() return data.Broken end)))

            if self.Tool and not self.Recharge then
                Services.SoundService.playSound('Item Repair Up')
            end
        end
    end
end

function Repair:Cancel()
    if self.Picker:IsOpen() then
        self.Picker:Close()
    else
        self:Send(1)
    end
end

function Repair:Destroy()
    self.Picker:Close()
    self.Modal.Close()
    self.Modal.Root:Destroy()
end

return table.freeze(Repair)
