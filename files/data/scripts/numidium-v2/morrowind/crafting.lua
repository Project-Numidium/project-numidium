local Operations, Rules = ...
local Records = Operations.Records
local Enum = Operations.Enum
local ApparatusType = Enum.ApparatusType
local EffectFlags = {
    NoDuration = 0x4,
    NoMagnitude = 0x8,
    Harmful = 0x10,
    AllowSpellmaking = 0x200,
    AllowEnchanting = 0x400,
    AppliedOnce = 0x1000,
}

local function MaximumCharge(item)
    local enchantment = item.Record and item.Record.Enchantment
    return if enchantment then Rules.MaximumCharge(Records, enchantment) else Operations.Charge(item)
end

local stages = {
    Alchemy = {'Ingredient', 'Second ingredient'},
    Repair = {'Damaged item'},
    Recharge = {'Charged item'},
    Enchant = {'Soul gem', 'Equipment', 'Spell'},
    Spellmaking = {'Spell', 'Second spell'},
}

local Crafting = {}
Crafting.__index = Crafting

function Crafting.new(actor, vendor, tool, action)
    local self = setmetatable({}, Crafting)
    self.Actor = actor
    self.Vendor = vendor
    self.Tool = tool
    self.Action = action
    self.Revision = actor.Inventory.Revision
    self.Stage = if action == 'Enchant' and tool then 2 else 1
    self.Price = 0
    self.Amount = 0

    if vendor then
        Operations.Prepare(vendor)
    end

    return self
end

local function SharedEffects(first, second)
    local effects = {}

    if first.Record == second.Record then
        return effects
    end

    for _, left in first.Record.Effects do
        for _, right in second.Record.Effects do
            if left.EffectId == right.EffectId and left.SkillId == right.SkillId and left.AttributeId == right.AttributeId then
                local effect = Records.MagicEffects:Get(left.EffectId)

                if effect and effect.BaseCost > 0 then
                    table.insert(effects, {Record = effect, SkillId = left.SkillId, AttributeId = left.AttributeId})
                end

                break
            end
        end
    end

    return effects
end

local function GetToolQualities(actor)
    local qualities = {}

    for _, item in actor.Inventory:GetItems() do
        if item:IsA('Apparatus') then
            local tool = item.Record
            qualities[tool.Type] = math.max(qualities[tool.Type] or 0, tool.Quality)
        end
    end

    return qualities
end

local function ApplyTools(value, flags, qualities)
    local harmful = bit32.btest(flags, EffectFlags.Harmful)
    local both = not bit32.btest(flags, EffectFlags.NoMagnitude + EffectFlags.NoDuration)
    local tool = if harmful then qualities[ApparatusType.Alembic] else qualities[ApparatusType.Retort]
    local calcinator = qualities[ApparatusType.Calcinator]

    if tool and calcinator then
        if harmful then
            return value / (2 * tool + 3 * calcinator)
        end

        return value + (if both then 2 * tool + calcinator else 2 / 3 * (tool + calcinator) + 0.5)
    elseif tool then
        if harmful then
            return value / (1 + tool)
        end

        return value + tool + (if both then 0 else 0.5)
    elseif calcinator then
        return value + calcinator + (if both then 0 else 0.5)
    end

    return value
end

function Crafting:CanUse(item, stage)
    if item == self.Tool or item == self.First or item.EquippedSlot or item.Script ~= '' or item.Faction ~= ''
        or (item.Owner ~= '' and item.Owner ~= 'player') or item:GetAttribute('Bound') or item:GetAttribute('Cursed') then
        return false
    end

    if stage == 'Soul gem' then
        return item.Soul ~= ''
    elseif stage == 'Ingredient' then
        return item:IsA('Ingredient')
    elseif stage == 'Second ingredient' then
        return item:IsA('Ingredient') and #SharedEffects(self.First, item) > 0
    end

    if item.Count ~= 1 then
        return false
    end

    if stage == 'Charged item' then
        return item.Charge >= 0 and item.Charge < MaximumCharge(item)
    end

    local equipment = item:IsA('Weapon') or item:IsA('Armor')

    if stage == 'Damaged item' then
        local maximum = item.Record.Health

        return equipment and maximum and item.Condition >= 0 and item.Condition < maximum
    end

    return (equipment or item:IsA('Clothing')) and not item.Record.Enchantment and item.Record.EnchantCapacity > 0
end

local function GetMagicCosts(effects, enchanting)
    local multiplier = Operations.Setting('feffectcostmult') or 1
    local cost = 0
    local points = 0

    for _, effect in effects do
        local record = Records.MagicEffects:Get(effect.EffectId)
        local low = math.max(1, effect.Min or 0)
        local high = math.max(1, effect.Max or 0)
        local area = math.max(1, effect.Area or 0)
        local duration = effect.Duration or 0

        if not enchanting then
            if bit32.btest(record.Flags, EffectFlags.NoMagnitude) then
                low, high = 1, 1
            end

            if bit32.btest(record.Flags, EffectFlags.NoDuration) then
                duration = 1
            elseif not bit32.btest(record.Flags, EffectFlags.AppliedOnce) then
                duration = math.max(duration, 1)
            end

            duration += 1
        end

        local effectCost = ((low + high) * duration + area) * record.BaseCost * multiplier * 0.05

        if enchanting then
            cost = math.max(1, cost + effectCost)
        else
            cost += math.max(1, effectCost)
        end

        if effect.Range == Enum.EffectRange.Target then
            cost *= 1.5
        end

        points += math.floor(cost)
    end

    return cost, points
end

function Crafting:CanChooseSpell(spell)
    local record = Records.Spells:Get(spell.Id)
    local used = if self.Spell then #Records.Spells:Get(self.Spell.Id).Effects else 0
    local enchanting = self.Action == 'Enchant'
    local permission = if enchanting then EffectFlags.AllowEnchanting else EffectFlags.AllowSpellmaking

    if not record or #record.Effects == 0 or #record.Effects + used > 8 or (self.Spell and spell.Id == self.Spell.Id) then
        return false
    end

    for _, entry in record.Effects do
        local effect = Records.MagicEffects:Get(entry.EffectId)

        if not effect or not bit32.btest(effect.Flags, permission) then
            return false
        end
    end

    if enchanting then
        local _, points = GetMagicCosts(record.Effects, true)
        local capacity = self.First.Record.EnchantCapacity * 10 * (Operations.Setting('fenchantmentmult') or 0.1)

        return points <= math.floor(capacity)
    end

    return true
end

function Crafting:List()
    local stage = stages[self.Action][self.Stage]
    self.Options = {}
    self.Offset = 0

    if stage == 'Spell' or stage == 'Second spell' then
        for _, spell in Operations.Services(self.Actor, self.Vendor or self.Actor, 'Known') do
            if self:CanChooseSpell(spell) then
                table.insert(self.Options, spell)
            end
        end
    else
        for _, item in self.Actor.Inventory:GetItems() do
            if self:CanUse(item, stage) then
                table.insert(self.Options, item)
            end
        end
    end

    return self:ShowPage()
end

function Crafting:ShowPage()
    local captions = {'Cancel'}
    local stage = stages[self.Action][self.Stage]

    for index = self.Offset + 1, math.min(self.Offset + 60, #self.Options) do
        table.insert(captions, self.Options[index].Name)
    end

    if self.Offset + 60 < #self.Options then
        table.insert(captions, 'More')
    end

    return self.Action .. ' - ' .. stage, captions
end

function Crafting:PreparePotion()
    local effects = SharedEffects(self.First, self.Second)
    local qualities = GetToolQualities(self.Actor)
    local factor = Operations.Stat(self.Actor, 'Alchemy') + 0.1 * Operations.Stat(self.Actor, 'Intelligence')
        + 0.1 * Operations.Stat(self.Actor, 'Luck')
    local strength = factor * self.Tool.Record.Quality * (Operations.Setting('fpotionstrengthmult') or 1)
    local magnitudeScale = Operations.Setting('fpotiont1magmult') or 1
    local durationScale = Operations.Setting('fpotiont1durmult') or 1

    local draft = Records.Potions:CreateDraft()
    draft.Name = effects[1].Record.Name
    draft.Weight = (self.First.Record.Weight + self.Second.Record.Weight) / 2
    draft.Value = math.floor(strength * (Operations.Setting('ialchemymod') or 1))
    draft.Model = 'm\\misc_potion_standard_01.nif'
    draft.Icon = 'm\\tx_potion_standard_01.dds'

    if draft.Name == '' then
        draft.Name = Operations.Setting(string.lower(effects[1].Record.NameSetting)) or effects[1].Record.RecordId
    end

    for _, entry in effects do
        local effect = entry.Record
        local flags = effect.Flags
        local base = strength / effect.BaseCost
        local magnitude = if bit32.btest(flags, EffectFlags.NoMagnitude) then 1 else ApplyTools(base / magnitudeScale, flags, qualities)
        local duration = if bit32.btest(flags, EffectFlags.NoDuration) then 1 else ApplyTools(base / durationScale, flags, qualities)

        draft.Effects:Add(effect, {
            SkillId = entry.SkillId,
            AttributeId = entry.AttributeId,
            Duration = math.clamp(math.round(duration), 1, 65535),
            Min = math.clamp(math.round(magnitude), 1, 65535),
            Max = math.clamp(math.round(magnitude), 1, 65535),
        })
    end

    self.Product = draft
    self.Chance = math.floor(factor) + 1
end

function Crafting:PrepareSpell()
    local draft = Records.Spells:CreateDraft()
    draft.Name = self.Spell.Name .. ' + ' .. self.OtherSpell.Name
    draft.Type = Enum.SpellType.Spell

    for _, spell in {self.Spell, self.OtherSpell} do
        for _, effect in Records.Spells:Get(spell.Id).Effects do
            table.insert(draft.Effects, effect)
        end
    end

    local cost = GetMagicCosts(draft.Effects, false)
    draft.Cost = math.floor(cost)

    self.Product = draft
    self.Price = math.max(1, math.floor(cost * (Operations.Setting('fspellmakingvaluemult') or 1)))
end

function Crafting:PrepareEnchantment()
    local spell = Records.Spells:Get(self.Spell.Id)
    local cost, points = GetMagicCosts(spell.Effects, true)

    local enchantment = Records.Enchantments:CreateDraft()
    enchantment.Type = Enum.EnchantmentType.WhenUsed
    enchantment.Cost = points
    enchantment.Charge = Operations.SoulCharge(self.Tool)

    for _, effect in spell.Effects do
        table.insert(enchantment.Effects, effect)
    end

    local collection = Records.Clothing

    if self.First:IsA('Armor') then
        collection = Records.Armor
    elseif self.First:IsA('Weapon') then
        collection = Records.Weapons
    end

    self.Product = collection:CreateDraft(self.First.Record)
    self.Product.Name = self.First.Name .. ' + ' .. self.Spell.Name
    self.Enchantment = enchantment

    if self.Vendor then
        self.Price = math.max(1, math.floor(cost * (Operations.Setting('fenchantmentvaluemult') or 1)))
    else
        local maximum = math.max(1, self.Actor:GetAttribute('MaxFatigue') or 1)
        local fatigue = math.clamp((self.Actor:GetAttribute('Fatigue') or maximum) / maximum, 0, 1)
        local fatigueTerm = (Operations.Setting('ffatiguebase') or 1) - (Operations.Setting('ffatiguemult') or 0) * (1 - fatigue)
        local chance = Operations.Stat(self.Actor, 'Enchant') + 0.2 * Operations.Stat(self.Actor, 'Intelligence')
            + 0.1 * Operations.Stat(self.Actor, 'Luck') - points * (Operations.Setting('fenchantmentchancemult') or 1)

        self.Chance = math.floor(chance * fatigueTerm)
    end
end

function Crafting:Confirm()
    self.Chance = 100

    if self.Action == 'Alchemy' then
        self:PreparePotion()
    elseif self.Action == 'Recharge' then
        self.Amount = MaximumCharge(self.First)
    elseif self.Action == 'Repair' then
        self.Amount = math.max(1, math.floor(Operations.Stat(self.Actor, 'Armorer') * 0.5))
    elseif self.Action == 'Spellmaking' then
        self:PrepareSpell()
    elseif self.Action == 'Enchant' then
        self:PrepareEnchantment()
    end

    local name = if self.Product then self.Product.Name else self.First.Name
    local price = if self.Price > 0 then string.format(' (%d gold)', self.Price) else ''
    self.Confirming = true

    return self.Action .. ' - ' .. name .. price .. '?', {'Cancel', 'Accept'}
end

function Crafting:Choose(index)
    if self.Actor.Inventory.Revision ~= self.Revision or index == 1 then
        return nil
    end

    if self.Confirming then
        local failed = self.Chance < 100 and math.random(0, 99) >= self.Chance
        local applied = Operations.Craft(self.Action, self.Actor, self.Vendor, self.Tool, self.First, self.Second,
            if self.Spell then self.Spell.Id else '', if self.OtherSpell then self.OtherSpell.Id else '',
            self.Revision, self.Price, self.Amount, self.Product, self.Enchantment, failed)

        if applied and failed then
            return 'Attempt failed.', {'OK'}
        elseif applied then
            return nil
        end

        return 'Unable to complete transaction.', {'Cancel'}
    end

    if index == 62 then
        self.Offset += 60
        return self:ShowPage()
    end

    local option = self.Options[self.Offset + index - 1]
    local stage = stages[self.Action][self.Stage]

    if stage == 'Soul gem' then
        self.Tool = option
    elseif stage == 'Spell' then
        self.Spell = option
    elseif stage == 'Second spell' then
        self.OtherSpell = option
    elseif stage == 'Second ingredient' then
        self.Second = option
    else
        self.First = option
    end

    self.Stage += 1

    if stages[self.Action][self.Stage] then
        return self:List()
    end

    return self:Confirm()
end

return table.freeze(Crafting)
