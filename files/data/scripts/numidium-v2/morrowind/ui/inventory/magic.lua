local UI = Numidium.UI
local Services = Numidium.Services
local Combat = Services.CombatService
local Theme = UI.Morrowind
local Records = Numidium.Morrowind.Records
local Enum = Numidium.Morrowind.Enum
local LayoutVector = UI.LayoutVector
local Layout = require('scripts.numidium-v2.ui.layout')
local PanelLayout = require('scripts.numidium-v2.morrowind.ui.inventory.panel_layout')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local Confirmation = require('scripts.numidium-v2.morrowind.ui.components.confirmation')
local View = require('scripts.numidium-v2.morrowind.ui.tooltips.view')
local Rules = require('scripts.numidium-v2.morrowind.magic_rules')
local Effects = require('scripts.numidium-v2.morrowind.ui.components.active_effects')
local Equipment = require('scripts.numidium-v2.morrowind.equipment')

local Magic = {}
Magic.__index = Magic

local function Translate(key, fallback)
    return Services.L10NService:GetGameString(key, fallback)
end

function Magic.new(window)
    local self = setmetatable({}, Magic)
    self.Tooltip = Theme.Tooltip.new(window.Root.Parent)
    self.View = View.new(self.Tooltip)
    self.Forget = Services.ReplicationService:GetEvent('Numidium.ForgetSpell')
    self.Buttons = {}

    Services.PlayerControlService.InputStep:Connect(function(state) self:OnInputStep(state) end)
    Services.InventoryService.Resolved:Connect(function(result) self:OnEquipped(result) end)

    local content = window.Root:FindFirstDescendantByName('InnerContent')
    local body = Layout.Column(content, 6, UI.Insets.new(8, 8, 8, 8))
    self.Confirmation = Confirmation.new(window.Root, content)
    self.Effects = Effects.new(body, self.Tooltip, self.View)

    local scroll, frame = PanelLayout.Scroll(body)
    frame.Size = LayoutVector.new(1, 0, 0, 0)
    frame.FlexGrow = 1
    self.Scroll = scroll

    local footer = Layout.Row(body, 5)
    footer.Size = LayoutVector.new(1, 0, 0, 24)
    self.Filter = UI.TextBox.new()
    self.Filter.Name = 'MagicFilter'
    self.Filter.Size = LayoutVector.new(0, 0, 1, 0)
    self.Filter.FlexGrow = 1
    self.Filter.Parent = footer
    self.Delete = Controls.CreateButton(footer, Translate('sDelete', 'Delete'))

    self.Delete.Activated:Connect(function() self:AskDelete(self.Selected) end)
    return self
end

function Magic:AskDelete(entry)
    if not entry then
        return
    end

    self.Tooltip:Hide()

    if entry.Item or entry.Record.Type ~= Enum.SpellType.Spell or self.Protected[string.lower(entry.Id)] then
        self.Confirmation:Open(Translate('sDeleteSpellError', 'This spell cannot be deleted.'))
        return
    end

    local question = Translate('sQuestionDeleteSpell', 'Delete %s?'):gsub('%%s', function() return entry.Name end)
    self.Confirmation:Open(question, function() self.Forget:FireServer(entry.Id) end, self.Delete.Root)
end

function Magic:OnInputStep(state)
    if not state.Enabled or not state.InventoryEnabled or not Services.InventoryViewService:IsVisible('Magic') then
        return
    end

    local input = Services.InputActionService
    local nextSpell = input:WasPressed('CycleSpellRight')

    if nextSpell or input:WasPressed('CycleSpellLeft') then
        local actor = Services.PlayerService.LocalPlayer.Actor

        if actor and actor.Inventory then
            self:Cycle(actor, if nextSpell then 1 else -1)
        end
    end
end

function Magic:Cycle(actor, direction)
    self.Actor = actor
    local groups = self:Collect(actor, Combat:GetSpells())
    local selected = Combat:GetSelectedMagic()
    local entries = {}
    local current = if direction > 0 then 0 else 1

    for _, group in groups do
        for _, entry in group do
            table.insert(entries, entry)

            if entry.Id == selected then
                current = #entries
            end
        end
    end

    if #entries > 0 then
        self:Select(entries[(current - 1 + direction) % #entries + 1])
    end
end

function Magic:OnEquipped(result)
    local pending = self.Pending

    if not pending or pending.Sequence ~= result.Sequence then
        return
    end

    self.Pending = nil

    if result.Applied then
        local item = self.Actor.Equipment:GetItem(pending.Slot)

        if item and item.Record == pending.Record then
            Combat:SelectMagic(nil, item)
        end
    end
end

function Magic:Select(entry, event)
    self.Pending = nil

    if event and event.Shift then
        self:AskDelete(entry)
        return
    end

    local item = entry.Item

    if item then
        if not item.IsValid then
            return
        end

        local slots = Equipment.GetSlots(item, Enum)

        if not item.EquippedSlot and #slots > 0 then
            local slot = slots[1]

            for _, candidate in slots do
                if not self.Actor.Equipment:GetRecord(candidate) then
                    slot = candidate
                    break
                end
            end

            local sequence = Services.InventoryService:Request('Equip', item, 1, nil, slot)

            if sequence then
                self.Pending = {Sequence = sequence, Slot = slot, Record = item.Record}
            end

            return
        end
    end

    Combat:SelectMagic(entry.Id, item)
end

function Magic:CreateGroup(group, title, detail)
    local heading = false
    local filter = string.lower(self.Filter.Text)

    for _, entry in group do
        if not string.find(string.lower(entry.Name), filter, 1, true) then
            continue
        end

        if not heading then
            PanelLayout.Group(self.Rows, title, #self.Buttons > 0, detail)
            heading = true
        end

        local button = Theme.ListItem.new(if detail then entry.Name else nil)
        button.Root.Size = LayoutVector.new(1, 0, 0, 18)
        button.Root.Name = 'MagicEntry_' .. entry.Id
        button.Root.Parent = self.Rows
        button.Label.Text = if detail then '' else entry.Name
        entry.Button = button

        button.Activated:Connect(function(event) self:Select(entry, event) end)
        self.Tooltip:Bind(button.Root, function()
            if entry.Item then
                self.View:RenderItem(entry.Item, false, false)
            else
                self.View:RenderSpell(entry.Record)
            end
        end)
        table.insert(self.Buttons, entry)
    end
end

function Magic:Collect(actor, known)
    local powers, spells, items = {}, {}, {}

    for _, id in known do
        local record = Records.Spells:Get(id)

        if record then
            local entry = {Id = id, Record = record, Name = record.Name}

            table.insert(if record.Type == Enum.SpellType.Power then powers else spells, entry)
        end
    end

    for _, item in actor.Inventory:GetItems() do
        local record = item.Record and item.Record.Enchantment

        if record and (record.Type == Enum.EnchantmentType.WhenUsed or record.Type == Enum.EnchantmentType.CastOnce) then
            local entry = {Id = item.Id, Record = record, Name = item.Name, Item = item}
            table.insert(items, entry)
        end
    end

    local groups = {powers, spells, items}

    for _, group in groups do
        table.sort(group, function(a, b)
            local left, right = string.lower(a.Name), string.lower(b.Name)
            return if left == right then a.Id < b.Id else left < right
        end)
    end

    return groups
end

function Magic:Build(actor, known)
    if self.Rows then
        self.Tooltip:Hide()
        self.Rows:Destroy()
    end

    self.Rows = Layout.Column(self.Scroll.Content, 0, UI.Insets.new(0, 0, 4, 0))
    self.Rows.Size = LayoutVector.new(1, 0, 0, 0)
    self.Rows.FitHeightToContent = true
    self.Buttons = {}
    self.Entries = {}
    self.Protected = Rules.Inherited(Records, actor)

    local groups = self:Collect(actor, known)
    local powers, spells, items = groups[1], groups[2], groups[3]

    for _, group in groups do
        for _, entry in group do
            self.Entries[entry.Id] = entry
        end
    end

    self:CreateGroup(powers, Translate('sPowers', 'Powers'))
    self:CreateGroup(spells, Translate('sSpells', 'Spells'), Translate('sCostChance', 'Cost/Chance'))
    self:CreateGroup(items, Translate('sMagicItem', 'Magic Items'), Translate('sCostCharge', 'Cost/Charge'))
end

function Magic:Update(actor, dt)
    local selected = Combat:GetSelectedMagic()
    self.RefreshIn = (self.RefreshIn or 0) - (dt or 1)

    if self.RefreshIn > 0 and self.SelectedId == selected and self.Query == self.Filter.Text
        and self.InventoryRevision == actor.Inventory.Revision then
        return
    end

    self.SelectedId = selected
    self.Query = self.Filter.Text
    self.RefreshIn = 0.2
    self.InventoryRevision = actor.Inventory.Revision
    self.Actor = actor

    local known = Combat:GetSpells()
    local parts = table.clone(known)

    for _, item in actor.Inventory:GetItems() do
        if item.Record and item.Record.Enchantment then
            table.insert(parts, item.Id)
        end
    end

    local key = self.Filter.Text .. '\n' .. table.concat(parts, '/')

    if key ~= self.Key then
        self:Build(actor, known)
        self.Key = key
    end

    self.Selected = self.Entries[selected]
    self.Window.Heading.Text = if self.Selected then self.Selected.Name else Translate('sMagic', 'Magic')

    if selected and not self.Selected then
        Combat:SelectMagic(nil)
    end

    local stats = actor.Morrowind.Stats
    local uses = actor.Morrowind.PowerUses or {}
    local date = Services.TimeService:GetTime()

    for _, entry in self.Buttons do
        local record = entry.Record
        local button = entry.Button
        button.SetSelected(self.Selected == entry)

        if entry.Item then
            local cost = Rules.Charge(Rules.EnchantmentCost(Records, record), stats.Skills.Enchant.Modified or 10)
            local charge = if entry.Item.Charge < 0 then record.Charge else math.floor(entry.Item.Charge)

            button.Label.Text = if record.Type == Enum.EnchantmentType.CastOnce then '' else cost .. '/' .. charge
        elseif record.Type == Enum.SpellType.Spell then
            local cost, chance = Rules.Spell(Records, record, stats, actor:GetAttribute('Sound'))
            if (actor:GetAttribute('Silence') or 0) > 0 or cost > (stats.Magicka.Current or 0) then
                chance = 0
            end

            button.Label.Text = cost .. '/' .. math.floor(chance)
        else
            local used = uses[entry.Id]
            button.Root.Opacity = if used and date.DaysPassed * 24 + date.Hour < used + 24 then 0.5 else 1
        end
    end

    self.Effects:Update(actor)
end

return table.freeze(Magic)
