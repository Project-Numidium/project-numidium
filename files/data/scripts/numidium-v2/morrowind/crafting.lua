local Operations, Rules, Crime = ...
local Records = Operations.Records
local Enum = Operations.Enum
local EffectFlags = {AllowEnchanting = 0x400}
local bottles = {'standard', 'bargain', 'cheap', 'fresh', 'exclusive', 'quality'}

local function MaximumCharge(item)
    local enchantment = item.Record and item.Record.Enchantment
    return if enchantment then Rules.MaximumCharge(Records, enchantment) else Operations.Charge(item)
end

local stages = {
    Recharge = {'Charged item'},
    Enchant = {'Soul gem', 'Equipment', 'Spell'},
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

function Crafting:CanUse(item, stage)
    if item == self.Tool or item == self.First or item.EquippedSlot or item.Script ~= '' or item.Faction ~= ''
        or (item.Owner ~= '' and item.Owner ~= 'player') or item:GetAttribute('Bound') or item:GetAttribute('Cursed') then
        return false
    end

    if stage == 'Soul gem' then
        return item.Soul ~= ''
    end

    if item.Count ~= 1 then
        return false
    end

    if stage == 'Charged item' then
        return item.Charge >= 0 and item.Charge < MaximumCharge(item)
    end

    local equipment = item:IsA('Weapon') or item:IsA('Armor')

    return (equipment or item:IsA('Clothing')) and not item.Record.Enchantment and item.Record.EnchantCapacity > 0
end

local function GetEnchantmentCosts(effects)
    local multiplier = Operations.Setting('feffectcostmult') or 1
    local cost = 0
    local points = 0

    for _, effect in effects do
        local record = Records.MagicEffects:Get(effect.EffectId)
        local low = math.max(1, effect.Min or 0)
        local high = math.max(1, effect.Max or 0)
        local area = math.max(1, effect.Area or 0)
        local duration = effect.Duration or 0

        local effectCost = ((low + high) * duration + area) * record.BaseCost * multiplier * 0.05
        cost = math.max(1, cost + effectCost)

        if effect.Range == Enum.EffectRange.Target then
            cost *= 1.5
        end

        points += math.floor(cost)
    end

    return cost, points
end

function Crafting:CanChooseSpell(spell)
    local record = Records.Spells:Get(spell.Id)
    if not record or #record.Effects == 0 or #record.Effects > 8 then
        return false
    end

    for _, entry in record.Effects do
        local effect = Records.MagicEffects:Get(entry.EffectId)

        if not effect or not bit32.btest(effect.Flags, EffectFlags.AllowEnchanting) then
            return false
        end
    end

    local _, points = GetEnchantmentCosts(record.Effects)
    local capacity = self.First.Record.EnchantCapacity * 10 * (Operations.Setting('fenchantmentmult') or 0.1)

    return points <= math.floor(capacity)
end

function Crafting:List()
    local stage = stages[self.Action][self.Stage]
    self.Options = {}
    self.Offset = 0

    if stage == 'Spell' then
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

local function MakePotion(name, recipe)
    local draft = Records.Potions:CreateDraft()
    local bottle = bottles[math.random(#bottles)]

    draft.Name = name
    draft.Weight = recipe.Weight
    draft.Value = recipe.Value
    draft.Model = 'm\\misc_potion_' .. bottle .. '_01.nif'
    draft.Icon = 'm\\tx_potion_' .. bottle .. '_01.dds'

    for _, entry in recipe.Effects do
        table.insert(draft.Effects, entry)
    end

    return draft
end

function Crafting.RepairMaximum(item)
    local record = item.Record

    if not record or not (item:IsA('Armor') or (item:IsA('Weapon') and record.Type < Enum.WeaponType.MarksmanThrown)) then
        return nil
    end

    if record.Health and item.Condition >= 0 and item.Condition < record.Health then
        return record.Health
    end

    return nil
end

function Crafting:RepairPage(result, broken)
    local inventory = self.Actor.Inventory
    self.Revision = inventory.Revision

    if self.Tool and (not self.Tool.IsValid or self.Tool.Parent ~= inventory) then
        self.Tool = nil
    end

    return '', {'Cancel', 'Repair', 'Select'}, {
        Anchor = inventory,
        Repair = true,
        Tool = if self.Tool then self.Tool.Id else '',
        Result = result,
        Broken = broken,
    }
end

local function UsableTool(item)
    return item and item:IsA('Repair') and item.Condition > 0 and item.Record and item.Record.Quality
end

function Crafting:Repair(index, fields)
    local actor = self.Actor
    local inventory = actor.Inventory

    if inventory.Revision ~= self.Revision or not fields or #fields ~= 1 then
        return self:RepairPage()
    end

    local item

    for _, candidate in inventory:GetItems() do
        if candidate.Id == fields[1] then
            item = candidate
            break
        end
    end

    if index == 3 and UsableTool(item) then
        self.Tool = item
        return self:RepairPage('Selected')
    end

    local tool = self.Tool

    if index ~= 2 or not item or not Crafting.RepairMaximum(item) or not tool or not tool.IsValid
        or tool.Parent ~= inventory or not UsableTool(tool) then
        return self:RepairPage()
    end

    local stats = actor.Morrowind.Stats
    local strength = stats.Attributes.Strength
    local luck = stats.Attributes.Luck
    local armorer = stats.Skills.Armorer
    local rating = (if armorer then armorer.Modified else 0)
        + 0.1 * (if strength then strength.Modified else 0) + 0.1 * (if luck then luck.Modified else 0)
    -- The same roll controls both success and the amount restored.
    local roll = math.random(0, 99)
    local success = roll <= rating * Crime.Combat.FatigueTerm(actor)
    local multiplier = Operations.Setting('frepairamountmult') or 3
    local amount = if success then math.max(1, math.floor(multiplier * tool.Record.Quality * roll)) else 0
    local broken = if tool.Condition == 1 then tool.Name else nil
    local record = tool.Record

    if not Operations.Craft('Condition', actor, nil, tool, item, '', self.Revision, 0, amount) then
        return self:RepairPage()
    end

    Crime.Combat.Magic:BreakInvisibility(actor)

    if success then
        if item.IsValid and item.Script ~= '' and Crime.ScriptService then
            Crime.ScriptService:SetObjectLocal(actor, item, 'OnPCRepair', 1)
        end

        Crime.Combat.Progression:Use(actor, 'Armorer', 1)
    end

    if broken then
        self.Tool = nil

        for _, nextTool in inventory:GetItems() do
            if nextTool.Record == record and UsableTool(nextTool) then
                self.Tool = nextTool
                break
            end
        end
    end

    return self:RepairPage(if success then 'Success' else 'Failure', broken)
end

function Crafting:BrewingPage(message, made)
    self.Revision = self.Actor.Inventory.Revision

    return '', {'Cancel', 'Create'}, {
        Alchemy = true,
        Result = message,
        Made = made,
    }
end

function Crafting:Brew(fields)
    local actor = self.Actor
    local inventory = actor.Inventory

    if not fields or #fields < 6 or #fields > 10 or inventory.Revision ~= self.Revision then
        return self:BrewingPage('Invalid')
    end

    local items = {}
    local tools = {}
    local ingredients = {}
    local selected = {}
    local name = fields[1]
    local attempts = tonumber(fields[2])

    if not attempts or attempts < 1 or attempts > 2147483647 or attempts % 1 ~= 0 then
        return self:BrewingPage('Invalid')
    end

    for _, item in inventory:GetItems() do
        items[item.Id] = item
    end

    for slot = 1, 4 do
        local id = fields[slot + 2]

        if id ~= '' then
            local item = items[id]

            if not item or not item:IsA('Apparatus') or item.Record.Type ~= slot - 1 then
                return self:BrewingPage('Invalid')
            end

            tools[slot] = item
        end
    end

    if not tools[1] then
        return self:BrewingPage('sNotifyMessage45')
    end

    for i = 7, #fields do
        local item = items[fields[i]]

        if not item or not item:IsA('Ingredient') or selected[item.Record.RecordId] or item.EquippedSlot
            or item:GetAttribute('Bound') then
            return self:BrewingPage('Invalid')
        end

        selected[item.Record.RecordId] = true
        attempts = math.min(attempts, item.Count)
        table.insert(ingredients, item)
    end

    if #ingredients < 2 then
        return self:BrewingPage('sNotifyMessage6a')
    elseif #name > 240 or not utf8.len(name) or name:find('%c') or not name:find('%S') then
        return self:BrewingPage('sNotifyMessage37')
    end

    local progression = Crime.Combat.Progression
    local recipe = Rules.Brew(Records, Enum.ApparatusType, actor.Morrowind.Stats, tools, ingredients)
    local made = 0

    -- Incompatible ingredients cost one set, even when a larger batch was requested.
    if not recipe.First then
        attempts = 1
    end

    -- Roll independently but commit runs of equal strength together. A skill increase
    -- changes the chance on the next roll. Strength updates after removing that set.
    local previous

    while attempts > 0 do
        local limit = progression:UsesUntilIncrease(actor, 'Alchemy')
        local batch = if previous then 1 else attempts
        local product = previous or recipe
        local successes = 0

        if #product.Effects == 0 or recipe.Factor < 0 then
            successes = 0
        elseif recipe.Factor >= 99 then
            batch = math.min(batch, limit)
            successes = batch
        else
            for i = 1, batch do
                if recipe.Factor >= math.random(0, 99) then
                    successes += 1

                    if successes == limit then
                        batch = i
                        break
                    end
                end
            end
        end

        local draft = if successes > 0 then MakePotion(name, product) else nil

        if not Operations.Produce(actor, inventory.Revision, ingredients, batch, successes, draft, 'Potions') then
            return self:BrewingPage('Invalid')
        end

        if recipe.First and made == 0 then
            Crime.Combat.Magic:BreakInvisibility(actor)
        end

        attempts -= batch
        made += successes
        previous = nil

        if successes > 0 and limit < math.huge then
            progression:Use(actor, 'Alchemy', successes)

            if attempts > 0 and successes == limit then
                previous = recipe
                recipe = Rules.Brew(Records, Enum.ApparatusType, actor.Morrowind.Stats, tools, ingredients)
            end
        end
    end

    return self:BrewingPage(if made > 0 then 'sPotionSuccess' else 'sNotifyMessage8', made)
end

function Crafting:PrepareEnchantment()
    local spell = Records.Spells:Get(self.Spell.Id)
    local cost, points = GetEnchantmentCosts(spell.Effects)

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

    if self.Action == 'Recharge' then
        self.Amount = MaximumCharge(self.First)
    elseif self.Action == 'Enchant' then
        self:PrepareEnchantment()
    end

    local name = if self.Product then self.Product.Name else self.First.Name
    local price = if self.Price > 0 then string.format(' (%d gold)', self.Price) else ''
    self.Confirming = true

    return self.Action .. ' - ' .. name .. price .. '?', {'Cancel', 'Accept'}
end

function Crafting:Choose(index, fields)
    if self.Action == 'Repair' then
        if index ~= 1 then
            return self:Repair(index, fields)
        end

        return nil
    end

    if self.Action == 'Alchemy' then
        if index == 2 then
            return self:Brew(fields)
        end

        return nil
    end

    if self.Actor.Inventory.Revision ~= self.Revision or index == 1 then
        return nil
    end

    if self.Confirming then
        local failed = self.Chance < 100 and math.random(0, 99) >= self.Chance
        local applied = Operations.Craft(self.Action, self.Actor, self.Vendor, self.Tool, self.First,
            if self.Spell then self.Spell.Id else '',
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
