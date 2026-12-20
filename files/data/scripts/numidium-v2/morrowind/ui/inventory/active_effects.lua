local UI = Numidium.UI
local Records = Numidium.Morrowind.Records
local Enum = Numidium.Morrowind.Enum
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Magic = require('scripts.numidium-v2.morrowind.ui.tooltips.magic')
local Description = require('scripts.numidium-v2.morrowind.ui.tooltips.description')
local Rules = require('scripts.numidium-v2.morrowind.magic_rules')

local Effects = {}
Effects.__index = Effects

function Effects.new(parent, tooltip, view)
    local self = setmetatable({}, Effects)
    self.Frame = UI.Morrowind.Box.new(parent, UI.LayoutVector.new(1, 0, 0, 22))
    self.Tooltip = tooltip
    self.View = view
    return self
end

local function AddEffect(groups, effect, source, power)
    local data = Magic.DescribeEffect(effect, true)

    if data.Unknown then
        return
    end

    local group = groups[data.Name]

    if not group then
        group = {Icon = data.Icon, Description = Description.new(data.Name)}
        groups[data.Name] = group
    end

    local amount = power or data.MinMagnitude
    local suffix = if data.MagnitudeUnit == 'TimesInt' then tostring(amount / 10) .. 'x INT'
        elseif data.MagnitudeUnit == 'Percentage' then tostring(amount) .. '%'
        elseif data.MagnitudeUnit == 'None' then ''
        else tostring(math.floor(amount))

    group.Description:Line(source .. ' ' .. suffix)
end

function Effects:Update(actor)
    local groups = {}
    local ids = Rules.Inherited(Records, actor)

    for id in ids do
        local spell = Records.Spells:Get(id)

        if spell and spell.Type == Enum.SpellType.Ability then
            for _, effect in spell.Effects do
                AddEffect(groups, effect, spell.Name)
            end
        end
    end

    for _, item in actor.Inventory:GetItems() do
        local enchantment = item.EquippedSlot and item.Record and item.Record.Enchantment

        if enchantment and enchantment.Type == Enum.EnchantmentType.ConstantEffect then
            for _, effect in enchantment.Effects do
                AddEffect(groups, effect, item.Name)
            end
        end
    end

    for _, effect in actor.Morrowind.ActiveEffects or {} do
        local data = {EffectId = effect.Id, AttributeId = effect.Stat, SkillId = effect.Stat}
        AddEffect(groups, data, effect.Source or effect.Id, effect.Power)
    end

    local keys = {}

    for name in groups do
        table.insert(keys, name)
    end

    table.sort(keys)
    self.Groups = groups

    local key = table.concat(keys, '/')

    if self.Key == key then
        return
    end

    self.Key = key

    if self.Row then
        self.Tooltip:Hide()
        self.Row:Destroy()
    end

    self.Row = Layout.Row(self.Frame, 0, UI.Insets.new(3, 3, 3, 3))

    for _, name in keys do
        local cell = UI.Frame.new()
        cell.Size = UI.LayoutVector.new(0, 16, 0, 16)
        cell.Parent = self.Row

        Image.new(cell, groups[name].Icon, UI.LayoutVector.new(1, 0, 1, 0))
        self.Tooltip:Bind(cell, function() self.View:Render(self.Groups[name].Description) end)
    end
end

return table.freeze(Effects)
