local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Services = Numidium.Services
local L10N = Services.L10NService
local Translate = L10N.GetContext('Interface')
local Records = Numidium.Morrowind.Records
local Layout = require('scripts.numidium-v2.ui.layout')
local Rules = require('scripts.numidium-v2.morrowind.magic_rules')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')
local ClassStats = require('scripts.numidium-v2.morrowind.ui.class.stats')
local EffectEditor = require('scripts.numidium-v2.morrowind.ui.conversation.effect_editor')
local Magic = require('scripts.numidium-v2.morrowind.ui.tooltips.magic')
local SpellEffect = require('scripts.numidium-v2.morrowind.ui.spell_effect')
local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')

local Enchanting = require('scripts.numidium-v2.morrowind.ui.conversation.enchanting')

local Spellmaking = {}
Spellmaking.__index = Spellmaking

local function Notify(key)
    local messages = MessageStack.Get()
    messages.Root:BringToFront()
    messages:Show(L10N:GetGameString(key, ''))
end

local function CreateValue(parent, width)
    local value = Picker.CreateLabel(parent, '0')
    value.TextColor = UI.Morrowind.Constants.TextColor
    value.Size = LayoutVector.new(0, width, 1, 0)
    value.TextAlignH = Alignment.End
    return value
end

local function CreateMetric(window, parent, title, help)
    local row = Layout.Row(parent)
    row.Size = LayoutVector.new(1, 0, 0, 24)

    local label = Picker.CreateLabel(row, title)
    label.Size = LayoutVector.new(0, 0, 1, 0)
    label.FlexGrow = 1
    if help then
        window:BindHelp(label, help)
    end

    return CreateValue(row, 90)
end

local function CreatePanel(window, parent, title, help, width)
    local column = Layout.Column(parent, 2)
    column.Size = LayoutVector.new(0, width, 1, 0)
    column.FlexGrow = if width == 0 then 1 else 0

    local label = Picker.CreateLabel(column, title)
    window:BindHelp(label, help)

    local box = UI.Morrowind.Box.new(column, LayoutVector.new(1, 0, 0, 0))
    box.FlexGrow = 1

    local scroll = UI.Morrowind.ScrollPanel.new({WheelStep = 54})
    scroll.Root.Parent = Layout.Cell(box, UI.Insets.new(5, 4, 5, 4))
    return scroll
end

function Spellmaking.new(target, submit, data)
    local self = setmetatable({}, Spellmaking)
    self.Target = target
    self.Submit = submit
    self.Effects = {}
    local enchanting = data.Enchanting
    self.Window = if enchanting then Picker.new('Enchanting', 560, 448) else Picker.new('Spellmaking', 560, 394)

    local body = self.Window.Body
    local header = Layout.Row(body, if enchanting then 44 else 24)
    header.Size = LayoutVector.new(1, 0, 0, if enchanting then 102 else 48)
    header.FlexAlignItems = Alignment.Center

    local inputs = Layout.Column(header, 12)
    inputs.Size = LayoutVector.new(0, if enchanting then 264 else 246, 0, if enchanting then 92 else 30)
    local name = Layout.Row(inputs, 4)
    name.Size = LayoutVector.new(1, 0, 0, 30)
    name.FlexAlignItems = Alignment.Center

    local caption = Picker.CreateLabel(name, L10N:GetGameString('sName', 'Name'))
    caption.FitWidthToContent = true
    self.Window:BindHelp(caption, if enchanting then 'sEnchantmentHelp8' else 'sSpellmakingHelp1')

    self.Name = UI.TextBox.new()
    self.Name.Name = 'SpellName'
    self.Name.Size = LayoutVector.new(0, 0, 1, 0)
    self.Name.FlexGrow = 1
    self.Name.Parent = name
    self.Name.Submitted:Connect(function() self:Buy() end)

    local metrics = Layout.Column(header)
    metrics.Size = LayoutVector.new(0, 0, 1, 0)
    metrics.FlexGrow = 1

    if not enchanting then
        self.Cost = CreateMetric(self.Window, metrics, L10N:GetGameString('sEnchantmentMenu4', 'Point Cost'), 'sSpellmakingHelp2')
        self.Chance = CreateMetric(self.Window, metrics, L10N:GetGameString('sSpellmakingMenu1', 'Spell Chance'), 'sSpellmakingHelp3')
    end

    local panels = Layout.Row(body, 12, UI.Insets.new(4, 0, 2, 10))
    panels.Size = LayoutVector.new(1, 0, 0, 0)
    panels.FlexGrow = 1

    self.Available = CreatePanel(self.Window, panels, L10N:GetGameString('sMagicEffects', 'Magic Effects'), if enchanting then 'sEnchantmentHelp9' else 'sSpellmakingHelp5', 202)
    self.Selected = CreatePanel(self.Window, panels, L10N:GetGameString('sEffects', 'Effects'), if enchanting then 'sEnchantmentHelp10' else 'sSpellmakingHelp6', 0)

    local footer = self.Window:CreateFooter()
    if enchanting then
        self.Enchant = Enchanting.new(self, inputs, metrics, footer, CreateMetric, data.SelfEnchant)
    else
        self.Gold = CreateValue(footer, 0)
        self.Gold.FlexGrow = 1
        self.Gold.TextAlignH = Alignment.Start
    end

    if not data.SelfEnchant then
        self.Price = CreateValue(footer, 0)
        self.Price.FitWidthToContent = true
        self.Window:BindHelp(self.Price, if enchanting then 'sEnchantmentHelp6' else 'sSpellmakingHelp4')
    end

    local buy = if data.SelfEnchant then L10N:GetGameString('sCreate', 'Create') else L10N:GetGameString('sBuy', 'Buy')
    self.Accept = Picker.CreateButton(footer, buy, 48, function() self:Buy() end)
    self.Close = Picker.CreateButton(footer, Translate('Cancel'), 70, function() self:Cancel() end)
    self:Navigate(self.Name)
    self:Navigate(self.Accept.Root)
    self:Navigate(self.Close.Root)

    if self.Enchant then
        self:Navigate(self.Enchant.Item.Root)
        self:Navigate(self.Enchant.Gem.Root)
        self:Navigate(self.Enchant.Type.Root)
    end

    return self
end

function Spellmaking:Navigate(root)
    local function Move(event)
        local key = event.ScanCodeName or event.ButtonName
        local enchant = self.Enchant

        if self.Popup or self.Waiting or (enchant and enchant.Picker:IsOpen()) then
            return
        end

        if key == 'x' then
            self:Buy()
        elseif enchant and key == 'y' then
            enchant:Cycle()
        elseif enchant and key == 'leftshoulder' then
            enchant:Select(enchant.Item)
        elseif enchant and key == 'rightshoulder' then
            enchant:Select(enchant.Gem)
        elseif key == 'Tab' or key == 'Up' or key == 'Down' or key == 'dpup' or key == 'dpdown' then
            local order = {self.Name}

            if enchant then
                table.insert(order, enchant.Item.Root)
                table.insert(order, enchant.Gem.Root)
            end

            for _, list in {self.Links, self.Edits} do
                for _, widget in list do
                    table.insert(order, widget)
                end
            end

            if enchant then
                table.insert(order, enchant.Type.Root)
            end

            table.insert(order, self.Accept.Root)
            table.insert(order, self.Close.Root)
            local index = table.find(order, root)
            local previous = (key == 'Tab' and event.Shift) or key == 'Up' or key == 'dpup'
            order[(index + (if previous then -2 else 0)) % #order + 1]:Focus()
        end
    end

    root.KeyDown:Connect(Move)
    root.GamepadButtonDown:Connect(Move)
end

function Spellmaking:Show(page)
    if self.Revision == page.Revision then
        return
    end

    self.Revision = page.Revision
    self.Waiting = false
    self.Data = page.Data
    self:ListEffects()

    if self.Enchant then
        self.Enchant:Show(self.Data)
    else
        self.Gold.Text = L10N:GetGameString('sGold', 'Gold') .. ': ' .. self.Data.Gold
    end

    self:UpdateDraft()
    self.Window.Modal.Open(self.Name)

    if self.Data.Refusal then
        Notify(self.Data.Refusal)
    end
end

function Spellmaking:ListEffects()
    if self.Rows then
        self.Window:HideTooltip()
        self.Rows:Destroy()
    end

    self.Links = {}
    self.Rows = Layout.Column(self.Available.Content)
    self.Known = Rules.SpellmakingEffects(Records, Numidium.MorrowindServices.CombatService:GetSpells(), self.Enchant ~= nil)

    local entries = {}

    for id, record in self.Known do
        local name = L10N:GetGameString(record.NameSetting, '')

        if name ~= '' then
            table.insert(entries, {Id = id, Name = name, MagicEffect = record})
        end
    end

    table.sort(entries, function(a, b) return string.lower(a.Name) < string.lower(b.Name) end)

    for index, entry in entries do
        local button = Picker.CreateItem(self.Rows, entry.Name, false, function() self:Select(entry.Id) end)
        table.insert(self.Links, button.Root)
        self:Navigate(button.Root)
        self.Available.RevealOnFocus(button.Root)
        button.Root.Name = entry.Id
        self.Window:BindTooltip(button.Root, entries, index)
    end

    self.Available.Content.Size = LayoutVector.new(1, 0, 0, #entries * 18)
end

function Spellmaking:Select(id)
    if self.Popup or self.Waiting then
        return
    end

    self.Window:HideTooltip()

    local flags = self.Known[id].Flags
    local allowed, reason = Rules.CanAddEffect(self.Effects, id, flags)

    if not allowed then
        Notify(reason)
        return
    end

    if not bit32.btest(flags, 3) then
        self:AddEffect(id)
        return
    end

    local options = ClassStats.GetOptions()
    local kind = if bit32.btest(flags, 1) then 'Skill' else 'Attribute'

    self.Popup = options:OpenPicker(kind, self.Window.Modal.Content, function(stat)
        self:ClosePopup()
        self:AddEffect(id, stat.Id)
    end, function() self:Cancel() end, self.Name)
end

function Spellmaking:AddEffect(id, stat)
    local effect = EffectEditor.NewEffect(id, self.Known[id].Flags, stat)
    table.insert(self.Effects, effect)
    self:UpdateDraft()
    local flags = self.Known[id].Flags

    if not (bit32.btest(flags, 8) and (self.Constant or (bit32.btest(flags, 4) and bit32.band(flags, 0x1c0) == 0x40))) then
        self:Edit(#self.Effects, true)
    end
end

function Spellmaking:Edit(index, adding)
    if self.Popup or self.Waiting then
        return
    end

    self.Window:HideTooltip()
    self.Index = index
    self.Previous = if adding then nil else table.clone(self.Effects[index])
    self.Popup = EffectEditor.new(self.Window.Modal.Content, self.Effects[index], not adding,
        function() self:UpdateDraft() end, function(action) self:ClosePopup(action) end, self.Constant)
end

function Spellmaking:ClosePopup(action)
    self.Popup:Destroy()
    self.Popup = nil

    if self.Index then
        if action == 'Delete' or (action == 'Cancel' and not self.Previous) then
            table.remove(self.Effects, self.Index)
        elseif action == 'Cancel' then
            self.Effects[self.Index] = self.Previous
        end

        self.Index = nil
        self.Previous = nil
        self:UpdateDraft()
        self.Name:Focus()
    end
end

function Spellmaking:UpdateDraft()
    local stats = Services.PlayerService.LocalPlayer.Actor.Morrowind.Stats
    if self.Enchant then
        self.Quoted = self.Enchant:Update(stats)
    else
        local cost, chance, price = Rules.SpellmakingQuote(Records, self.Effects, stats, self.Data.Difference)
        self.Cost.Text = tostring(cost)
        self.Chance.Text = tostring(chance)
        self.Quoted = price
    end

    if self.Price then
        self.Price.Text = L10N:GetGameString('sBarterDialog7', 'Price') .. ' ' .. self.Quoted
    end

    if not self.Draft or #self.Effects ~= #self.Labels then
        self:CreateRows()
    end

    local width = 0

    for index, effect in self.Effects do
        local text = SpellEffect.Describe(Magic.DescribeEffect(effect), self.Constant)
        self.Labels[index].Text = text
        width = math.max(width, Services.FontService:MeasureText(text).X + 24)
    end

    self.Selected.Content.Size = LayoutVector.new(0, width, 0, #self.Effects * 24)
end

function Spellmaking:CreateRows()
    if self.Draft then
        self.Draft:Destroy()
    end

    self.Draft = Layout.Column(self.Selected.Content)
    self.Labels = {}
    self.Edits = {}

    for index, effect in self.Effects do
        local button = Picker.CreateItem(self.Draft, '', false, function() self:Edit(index, false) end)
        table.insert(self.Edits, button.Root)
        self:Navigate(button.Root)
        self.Selected.RevealOnFocus(button.Root)
        button.Root.Size = LayoutVector.new(1, 0, 0, 24)
        button.Label.Parent.Padding = UI.Insets.new(20, 0, 2, 0)

        local icon = Image.new(button.Root, Magic.DescribeEffect(effect).Icon, LayoutVector.new(0, 16, 0, 16))
        icon.Position = LayoutVector.new(0, 0, 0, 4)
        self.Labels[index] = button.Label
    end
end

function Spellmaking:Buy()
    if self.Popup or self.Waiting or (self.Enchant and self.Enchant.Picker:IsOpen()) then
        return
    end

    local name = self.Name.Text

    if self.Enchant then
        self:UpdateDraft()
    end

    if #self.Effects == 0 then
        Notify(if self.Enchant then 'sEnchantmentMenu11' else 'sNotifyMessage30')
    elseif not name:find('%S') or #name > 240 or name:find('%c') then
        Notify('sNotifyMessage10')
    elseif self.Enchant and self.Enchant:Validate() then
        Notify(self.Enchant:Validate())
    elseif self.Quoted > self.Data.Gold then
        Notify('sNotifyMessage18')
    else
        local fields = {name, tostring(self.Quoted)}

        if self.Enchant then
            table.insert(fields, self.Enchant.Item.Value.Id)
            table.insert(fields, self.Enchant.Gem.Value.Id)
            table.insert(fields, tostring(self.Enchant.Style))
        end

        for _, effect in self.Effects do
            table.insert(fields, table.concat({
                effect.EffectId, effect.Range, effect.Min, effect.Max, effect.Duration, effect.Area,
                effect.SkillId, effect.AttributeId,
            }, '|'))
        end

        self.Waiting = self.Submit(2, fields)
    end
end

function Spellmaking:Cancel()
    if self.Enchant and self.Enchant.Picker:IsOpen() then
        self.Enchant.Picker:Close()
    elseif self.Popup then
        self:ClosePopup('Cancel')
    elseif not self.Waiting then
        self.Waiting = self.Submit(1)
    end
end

function Spellmaking:Destroy()
    if self.Enchant then
        self.Enchant.Picker:Close()
    end

    if self.Popup then
        self.Popup:Destroy()
    end

    self.Window:Destroy()
end

return table.freeze(Spellmaking)
