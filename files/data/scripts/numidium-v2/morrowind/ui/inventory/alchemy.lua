local UI = Numidium.UI
local MW = UI.Morrowind
local Services = Numidium.Services
local Records = Numidium.Morrowind.Records
local Translate = Services.L10NService.GetContext('Interface')
local Alignment = Numidium.Enum.Alignment
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local Button = require('scripts.numidium-v2.ui.components.button')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Textures = require('scripts.numidium-v2.morrowind.ui.components.textures')
local ItemList = require('scripts.numidium-v2.morrowind.ui.inventory.item_list')
local ItemSlot = require('scripts.numidium-v2.morrowind.ui.inventory.item_slot')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')
local TooltipView = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local Magic = require('scripts.numidium-v2.morrowind.ui.tooltips.magic')
local Rules = require('scripts.numidium-v2.morrowind.magic_rules')
local fill = LayoutVector.new(1, 0, 1, 0)
local inset = UI.Insets.new(4, 4, 4, 4)
local slotNames = {'Mortar', 'Alembic', 'Calcinator', 'Retort'}

local Alchemy = {}
Alchemy.__index = Alchemy

local function Caption(key, fallback)
    return Services.L10NService:GetGameString(key, fallback)
end

local function Label(parent, text, height)
    local label = MW.Label.new(parent, text, LayoutVector.new(1, 0, 0, height or 20))
    label.TextAlignH = Alignment.Start
    label.TextAlignV = Alignment.Center
    return label
end

local function Input(parent, name, size)
    local box = UI.TextBox.new()
    box.Name = name
    box.Size = size
    box.Parent = parent
    return box
end

local function AddButton(row, text, callback, width)
    local button = Controls.CreateButton(row, text)
    button.Root.MinWidth = width or 0
    button.Activated:Connect(callback)
    return button
end

local function Spacer(row)
    local spacer = UI.Frame.new()
    spacer.Size = LayoutVector.new(0, 0, 0, 0)
    spacer.FlexGrow = 1
    spacer.Parent = row
end

local function NewPreview()
    return {Items = {}, Pending = {}, Counts = {}}
end

local function AddItem(preview, item)
    table.insert(preview.Items, item)
    preview.Counts[item] = item.Count
end

function Alchemy.new(target, submit)
    local self = setmetatable({}, Alchemy)
    self.Target = target
    self.Submit = submit
    self.Actor = Services.PlayerService.LocalPlayer.Actor
    self.Inventory = self.Actor.Inventory
    self.Tools = {}
    self.Ingredients = {}
    self.Suggested = ''

    self.Root = UI.Frame.new()
    self.Root.Name = 'AlchemyMode'
    self.Root.Size = fill
    self.Root.Overlay = true
    self.Root.ZIndex = 58
    self.Root.Parent = UI.Root

    self.Window = MW.TitledWindow.new(nil, {MinimumWidth = 460, MinimumHeight = 390})
    local root = self.Window.Root
    root.Name = 'Alchemy'
    root.Parent = self.Root
    self.Window.UseSavedBounds('Morrowind.Alchemy')

    self.Tooltip = MW.Tooltip.new(self.Root)
    self.View = TooltipView.new(self.Tooltip)
    local content = root:FindFirstDescendantByName('InnerContent')
    local body = Layout.Column(content, 6, UI.Insets.new(9, 8, 9, 8))
    local header = Layout.Row(body, 12)
    header.Size = LayoutVector.new(1, 0, 0, 30)
    header.FlexAlignItems = Alignment.Center

    local title = Label(header, Caption('sName', 'Name'))
    title.Size = LayoutVector.new(0, 0, 1, 0)
    title.FitWidthToContent = true
    self.Name = Input(header, 'PotionName', LayoutVector.new(0, 0, 1, 0))
    self.Name.FlexGrow = 1
    self.Name.Submitted:Connect(function() self:Create() end)

    self:CreateRecipe(body)
    local browser = Layout.Column(body)
    browser.Size = LayoutVector.new(1, 0, 0, 0)
    browser.FlexGrow = 1
    self.List = self:CreateList(browser, function(item) self:SelectIngredient(item) end)
    self:CreateFilter(browser)
    self:CreateFooter(body)
    self:CreatePicker()

    for _, item in self.Inventory:GetItems() do
        if item:IsA('Apparatus') then
            local slot = item.Record.Type + 1
            local previous = self.Tools[slot]

            if not previous or previous.Record.Quality < item.Record.Quality then
                self.Tools[slot] = item
            end
        end
    end

    self.Capture = Services.UIService:CaptureInput(self.Root, {Pause = true, InitialFocus = self.Name})
    Services.RunService.PreRender:Connect(function() self:Update() end, self.Root)
    return self
end

function Alchemy:Inspect(item, active, anchor)
    if not item or not active then
        self.Tooltip:Hide()
        return
    end

    self.Tooltip:ShowAfterDelay(anchor, function()
        if item.IsValid then
            self.View:RenderItem(item, false, false)
        else
            self.Tooltip:Hide()
        end
    end)
end

function Alchemy:CreateList(parent, selectItem)
    local box = MW.Box.new(parent, LayoutVector.new(1, 0, 0, 0))
    box.FlexGrow = 1

    local list = ItemList.new()
    list.Root.Parent = Layout.Cell(box, inset)
    list.Activated.Event:Connect(selectItem)
    list.Highlighted.Event:Connect(function(item, active, anchor) self:Inspect(item, active, anchor) end)
    return list
end

function Alchemy:CreateSlots(parent, caption, tools)
    local column = Layout.Column(parent, 4)
    column.Size = LayoutVector.new(1, 0, 0, 74)
    Label(column, caption)
    local row = Layout.Row(column, 10)
    row.Size = LayoutVector.new(1, 0, 0, 50)
    local slots = {}

    for index = 1, 4 do
        local box = MW.Box.new(row, LayoutVector.new(0, 50, 0, 50))
        local slot = ItemSlot.new()
        slots[index] = slot
        slot.Root.Parent = Layout.Cell(box, inset)
        slot.Highlighted.Event:Connect(function(active, anchor) self:Inspect(slot.Item, active, anchor) end)
        slot.Activated:Connect(function()
            if self.Waiting then
                return
            end

            if slot.Item then
                if tools then
                    self.Tools[index] = nil
                else
                    table.remove(self.Ingredients, index)
                end

                self:Refresh()
            elseif tools then
                self:OpenPicker(index)
            end
        end)
    end

    return slots
end

function Alchemy:CreateRecipe(parent)
    local row = Layout.Row(parent, 12)
    row.Size = LayoutVector.new(1, 0, 0, 154)
    local slots = Layout.Column(row, 6)
    slots.Size = LayoutVector.new(0, 230, 1, 0)

    self.ToolSlots = self:CreateSlots(slots, Caption('sApparatus', 'Apparatus'), true)
    self.IngredientSlots = self:CreateSlots(slots, Caption('sIngredients', 'Ingredients'), false)

    local column = Layout.Column(row, 4)
    column.Size = LayoutVector.new(0, 0, 1, 0)
    column.FlexGrow = 1
    Label(column, Caption('sCreatedEffects', 'Created Effects'))
    local box = MW.Box.new(column, LayoutVector.new(1, 0, 0, 130))
    self.Effects = MW.ScrollPanel.new({WheelStep = 24})
    self.Effects.Root.Parent = Layout.Cell(box, inset)
end

function Alchemy:CreatePicker()
    self.Picker = MW.MessageModal.new(self.Root, {
        Width = 380, Height = 288, Opaque = true, DimBackground = false, Background = self.Window.Root,
    })

    local body = Layout.Column(self.Picker.Content, 6, UI.Insets.new(8, 8, 8, 8))
    self.PickerTitle = Label(body, '')
    self.PickerList = self:CreateList(body, function(item)
        if item and item.IsValid and self.Picking then
            self.Tools[self.Picking] = item
            self:ClosePicker()
            self:Refresh()
        end
    end)

    local row = Layout.Row(body)
    row.Size = LayoutVector.new(1, 0, 0, 24)
    Spacer(row)
    AddButton(row, Caption('sCancel', 'Cancel'), function() self:ClosePicker() end)
end

function Alchemy:OpenPicker(index)
    self.Tooltip:Hide()
    self.Picking = index
    self.PickerTitle.Text = Caption('s' .. slotNames[index], slotNames[index])
    self.Picker.Open(nil, self.ToolSlots[index].Root)
    self:RefreshPicker()
end

function Alchemy:RefreshPicker()
    self.AvailableTools = NewPreview()

    for _, item in self.Inventory:GetItems() do
        if item:IsA('Apparatus') and item.Record.Type == self.Picking - 1 then
            AddItem(self.AvailableTools, item)
        end
    end

    self.PickerList:Update(self.Inventory, self.AvailableTools)
end

function Alchemy:ClosePicker()
    self.Tooltip:Hide()
    self.Picking = nil
    self.Picker.Close()
end

function Alchemy:CreateFilter(parent)
    local box = MW.Box.new(parent, LayoutVector.new(1, 0, 0, 36))
    local row = Layout.Row(box, 10, UI.Insets.new(6, 6, 6, 6))
    self.Mode = AddButton(row, Caption('sIngredients', 'Ingredients'), function() self:ToggleFilter() end)

    local host = UI.Frame.new()
    host.Size = LayoutVector.new(0, 0, 1, 0)
    host.FlexGrow = 1
    host.Parent = row
    self.Search = Input(host, 'IngredientSearch', fill)
    self.Search.TextChanged:Connect(function(text) self:Filter(text) end)

    local arrow = Button.new()
    local image = Image.new(arrow.Root, Textures.ScrollTextures.Vertical.Forward, LayoutVector.new(0, 14, 0, 11))
    image.Position = LayoutVector.new(0, 5, 0, 6)

    self.Dropdown = MW.Dropdown.new(self.Root)
    self.Choices = self.Dropdown.Add({
        Name = 'IngredientChoices',
        Trigger = arrow,
        Anchor = host,
        Parent = host,
        Position = LayoutVector.new(1, -25, 0, 0),
        Size = LayoutVector.new(0, 24, 1, 0),
        Choices = {},
        Select = function(text)
            self.Search.Text = text
            self:Filter(text)
        end,
    })
end

function Alchemy:CreateFooter(parent)
    local row = Layout.Row(parent, 6)
    row.Size = LayoutVector.new(1, 0, 0, 24)
    AddButton(row, '-', function() self:Adjust(-1) end, 42)
    self.Count = Input(row, 'BrewCount', LayoutVector.new(0, 95, 0, 24))
    self.Count.TextAlignH = Alignment.Center
    self.Count.Text = '1'
    self.Count.TextChanged:Connect(function(text)
        if text:find('%D') then
            self.Count.Text = text:gsub('%D', '')
        end
    end)
    self.Count.SelectionLost:Connect(function() self:Adjust(0) end)
    self.Count.Submitted:Connect(function() self:Create() end)
    AddButton(row, '+', function() self:Adjust(1) end, 42)
    Spacer(row)
    AddButton(row, Caption('sCreate', 'Create'), function() self:Create() end)
    AddButton(row, Caption('sCancel', 'Cancel'), function() self:Cancel() end)
end

function Alchemy:Adjust(delta)
    local count = tonumber(self.Count.Text:match('^%d+$') or '') or 1
    self.Count.Text = tostring(math.clamp(count + delta, 1, 2147483647))
end

function Alchemy:SelectIngredient(item)
    if self.Waiting or not item or not item.IsValid then
        return
    end

    for _, selected in self.Ingredients do
        if selected.Record.RecordId == item.Record.RecordId then
            return
        end
    end

    if #self.Ingredients < #self.IngredientSlots then
        table.insert(self.Ingredients, item)
        self:Refresh()
    end
end

function Alchemy:ToggleFilter()
    self.ByEffect = not self.ByEffect
    self.Mode.Label.Text = if self.ByEffect then Caption('sMagicEffects', 'Magic Effects')
        else Caption('sIngredients', 'Ingredients')
    self.Search.Text = ''
    self:Refresh()
end

function Alchemy:Filter(text)
    local query = string.lower(text)
    local preview = NewPreview()

    for item, labels in self.Labels do
        if query == '' then
            AddItem(preview, item)
        else
            for _, label in labels do
                if string.find(string.lower(label), query, 1, true) then
                    AddItem(preview, item)
                    break
                end
            end
        end
    end

    self.Preview = preview
    self.List:Update(self.Inventory, preview)
end

function Alchemy:RefreshChoices(selected, skills)
    local names = {}
    local choices = {}
    self.Labels = {}

    for _, item in self.Inventory:GetItems() do
        if not item:IsA('Ingredient') or selected[item.Record.RecordId] then
            continue
        end

        local labels = {}

        if self.ByEffect then
            for index, effect in item.Record.Effects do
                if Rules.KnowsEffect(Records, skills, index, true) then
                    table.insert(labels, Magic.DescribeEffect(effect, true).Name)
                end
            end
        else
            table.insert(labels, item.Name)
        end

        self.Labels[item] = labels

        for _, label in labels do
            if not names[label] then
                names[label] = true
                table.insert(choices, {Name = label, Label = label, Value = label})
            end
        end
    end

    table.sort(choices, function(a, b) return string.lower(a.Label) < string.lower(b.Label) end)
    self.Choices.SetChoices(choices)
    self:Filter(self.Search.Text)
end

function Alchemy:RefreshEffects(ingredients, skills)
    local effects = Rules.SharedEffects(ingredients)
    local suggestion = if effects[1] then Magic.DescribeEffect(effects[1], true).Name else ''

    if self.Name.Text == '' or self.Name.Text == self.Suggested then
        self.Name.Text = suggestion
    end

    self.Suggested = suggestion

    if self.Rows then
        self.Rows:Destroy()
    end

    self.Effects.Content.Size = LayoutVector.new(1, 0, 0, 24 * #effects)
    self.Rows = Layout.Column(self.Effects.Content)

    for index, effect in effects do
        local row = Layout.Row(self.Rows, 6)
        row.Size = LayoutVector.new(1, 0, 0, 24)
        row.FlexAlignItems = Alignment.Center

        if Rules.KnowsEffect(Records, skills, index, false) then
            local description = Magic.DescribeEffect(effect, true)
            Image.new(row, description.Icon, LayoutVector.new(0, 16, 0, 16))
            Label(row, description.Name).TextColor = MW.Constants.TextColor
        else
            Label(row, '?').TextColor = MW.Constants.TextColor
        end
    end
end

function Alchemy:RefreshSlot(slot, item, tool)
    if item then
        slot:SetItem(item, self.List:GetInfo(item), if tool then 1 else item.Count)
        return
    end

    slot.Item = nil
    slot.Icon.Source = nil
    slot.Shadow.Source = nil
    slot.Count.Text = ''
end

function Alchemy:Refresh()
    self.Tooltip:Hide()
    self.Revision = self.Inventory.Revision
    local skills = self.Actor.Morrowind.Stats.Skills
    self.Skill = skills.Alchemy and skills.Alchemy.Modified
    local selected = {}

    for i = #self.Ingredients, 1, -1 do
        local item = self.Ingredients[i]

        if item.IsValid and item.Parent == self.Inventory then
            selected[item.Record.RecordId] = true
        else
            table.remove(self.Ingredients, i)
        end
    end

    for i = 1, 4 do
        local tool = self.Tools[i]

        if tool and (not tool.IsValid or tool.Parent ~= self.Inventory) then
            self.Tools[i] = nil
        end

        self:RefreshSlot(self.ToolSlots[i], self.Tools[i], true)
        self:RefreshSlot(self.IngredientSlots[i], self.Ingredients[i], false)
    end

    self:RefreshEffects(self.Ingredients, skills)
    self:RefreshChoices(selected, skills)

    if self.Picking then
        self:RefreshPicker()
    end
end

function Alchemy:Update()
    if not self.Inventory.IsValid then
        return
    end

    local skill = self.Actor.Morrowind.Stats.Skills.Alchemy

    if self.Revision ~= self.Inventory.Revision or self.Skill ~= (skill and skill.Modified) then
        self:Refresh()
    end

    self.List:Update(self.Inventory, self.Preview)

    if self.Picking then
        self.PickerList:Update(self.Inventory, self.AvailableTools)
    end
end

function Alchemy:Show(page)
    if self.Page == page.Revision then
        return
    end

    self.Page = page.Revision
    self.Waiting = false
    local data = page.Data

    if data.Result then
        local text = if data.Result == 'Invalid' then Translate('InventoryActionRejected') else Caption(data.Result, '')

        if data.Made then
            Services.SoundService.playSound(if data.Made > 0 then 'potion success' else 'potion fail')

            if data.Made > 1 then
                text ..= ' ' .. (self.SubmittedName or self.Name.Text) .. ' (' .. tostring(data.Made) .. ')'
            end
        end

        local messages = MessageStack.Get()
        messages.Root:BringToFront()
        messages:Show(text)
    end

    self:Refresh()
end

function Alchemy:Create()
    if self.Waiting or self.Picking then
        return
    end

    self:Adjust(0)
    self.SubmittedName = if self.Name.Text == '' then self.Suggested else self.Name.Text

    if #self.SubmittedName > 240 then
        MessageStack.Get():Show(Caption('sNotifyMessage37', 'Enter a name.'))
        return
    end

    local fields = {self.SubmittedName, self.Count.Text}

    for i = 1, 4 do
        local tool = self.Tools[i]
        table.insert(fields, if tool and tool.IsValid then tool.Id else '')
    end

    for i = 1, 4 do
        local item = self.Ingredients[i]

        if item and item.IsValid then
            table.insert(fields, item.Id)
        end
    end

    self.Waiting = self.Submit(2, fields)
end

function Alchemy:Cancel()
    if self.Picking then
        self:ClosePicker()
    elseif not self.Dropdown.Close(true) and not self.Waiting then
        self.Waiting = self.Submit(1)
    end
end

function Alchemy:Destroy()
    self:ClosePicker()
    self.Capture:Release()
    self.Root:Destroy()
end

return table.freeze(Alchemy)
