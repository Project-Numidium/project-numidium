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
    window:BindHelp(label, help)
    return CreateValue(row, 75)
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

function Spellmaking.new(target, submit)
    local self = setmetatable({}, Spellmaking)
    self.Target = target
    self.Submit = submit
    self.Effects = {}
    self.Window = Picker.new('Spellmaking', 560, 394)

    local body = self.Window.Body
    local header = Layout.Row(body, 24)

    header.Size = LayoutVector.new(1, 0, 0, 48)
    header.FlexAlignItems = Alignment.Center

    local name = Layout.Row(header, 4)
    name.Size = LayoutVector.new(0, 246, 0, 30)
    name.FlexAlignItems = Alignment.Center

    local caption = Picker.CreateLabel(name, L10N:GetGameString('sName', 'Name'))
    caption.FitWidthToContent = true
    self.Window:BindHelp(caption, 'sSpellmakingHelp1')

    self.Name = UI.TextBox.new()
    self.Name.Name = 'SpellName'
    self.Name.Size = LayoutVector.new(0, 0, 1, 0)
    self.Name.FlexGrow = 1
    self.Name.Parent = name
    self.Name.Submitted:Connect(function() self:Buy() end)

    local metrics = Layout.Column(header)
    metrics.Size = LayoutVector.new(0, 0, 1, 0)
    metrics.FlexGrow = 1

    self.Cost = CreateMetric(self.Window, metrics, L10N:GetGameString('sEnchantmentMenu4', 'Point Cost'), 'sSpellmakingHelp2')
    self.Chance = CreateMetric(self.Window, metrics, L10N:GetGameString('sSpellmakingMenu1', 'Spell Chance'), 'sSpellmakingHelp3')

    local panels = Layout.Row(body, 12, UI.Insets.new(4, 0, 2, 10))
    panels.Size = LayoutVector.new(1, 0, 0, 0)
    panels.FlexGrow = 1

    self.Available = CreatePanel(self.Window, panels, L10N:GetGameString('sMagicEffects', 'Magic Effects'), 'sSpellmakingHelp5', 202)
    self.Selected = CreatePanel(self.Window, panels, L10N:GetGameString('sEffects', 'Effects'), 'sSpellmakingHelp6', 0)

    local footer = self.Window:CreateFooter()
    self.Gold = CreateValue(footer, 0)
    self.Gold.FlexGrow = 1
    self.Gold.TextAlignH = Alignment.Start
    self.Price = CreateValue(footer, 0)
    self.Price.FitWidthToContent = true
    self.Window:BindHelp(self.Price, 'sSpellmakingHelp4')

    Picker.CreateButton(footer, L10N:GetGameString('sBuy', 'Buy'), 48, function() self:Buy() end)
    Picker.CreateButton(footer, Translate('Cancel'), 70, function() self:Cancel() end)
    return self
end

function Spellmaking:Show(page)
    if self.Revision == page.Revision then
        return
    end

    self.Revision = page.Revision
    self.Waiting = false
    self.Data = page.Data
    self.Gold.Text = L10N:GetGameString('sGold', 'Gold') .. ': ' .. self.Data.Gold

    self:ListEffects()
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

    self.Rows = Layout.Column(self.Available.Content)
    self.Known = Rules.SpellmakingEffects(Records, Services.CombatService:GetSpells())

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
    self:Edit(#self.Effects, true)
end

function Spellmaking:Edit(index, adding)
    if self.Popup or self.Waiting then
        return
    end

    self.Window:HideTooltip()
    self.Index = index
    self.Previous = if adding then nil else table.clone(self.Effects[index])
    self.Popup = EffectEditor.new(self.Window.Modal.Content, self.Effects[index], not adding,
        function() self:UpdateDraft() end, function(action) self:ClosePopup(action) end)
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
    local cost, chance, price = Rules.SpellmakingQuote(Records, self.Effects, stats, self.Data.Difference)

    self.Cost.Text = tostring(cost)
    self.Chance.Text = tostring(chance)
    self.Price.Text = L10N:GetGameString('sBarterDialog7', 'Price') .. ' ' .. price
    self.Quoted = price

    if not self.Draft or #self.Effects ~= #self.Labels then
        self:CreateRows()
    end

    local width = 0

    for index, effect in self.Effects do
        local text = SpellEffect.Describe(Magic.DescribeEffect(effect), false)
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

    for index, effect in self.Effects do
        local button = Picker.CreateItem(self.Draft, '', false, function() self:Edit(index, false) end)
        button.Root.Size = LayoutVector.new(1, 0, 0, 24)
        button.Label.Parent.Padding = UI.Insets.new(20, 0, 2, 0)

        local icon = Image.new(button.Root, Magic.DescribeEffect(effect).Icon, LayoutVector.new(0, 16, 0, 16))
        icon.Position = LayoutVector.new(0, 0, 0, 4)
        self.Labels[index] = button.Label
    end
end

function Spellmaking:Buy()
    if self.Popup or self.Waiting then
        return
    end

    local name = self.Name.Text

    if #self.Effects == 0 then
        Notify('sNotifyMessage30')
    elseif not name:find('%S') or #name > 240 or name:find('%c') then
        Notify('sNotifyMessage10')
    elseif self.Quoted > self.Data.Gold then
        Notify('sNotifyMessage18')
    else
        local fields = {name, tostring(self.Quoted)}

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
    if self.Popup then
        self:ClosePopup('Cancel')
    elseif not self.Waiting then
        self.Waiting = self.Submit(1)
    end
end

function Spellmaking:Destroy()
    if self.Popup then
        self.Popup:Destroy()
    end

    self.Window:Destroy()
end

return table.freeze(Spellmaking)
