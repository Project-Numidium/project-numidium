local Operations, Rules, Crime = ...
local Records = Operations.Records
local Enum = Operations.Enum
-- Zero preserves the default of enchanting one projectile at a time.
local projectilesMultiplier = 0
local bottles = {'standard', 'bargain', 'cheap', 'fresh', 'exclusive', 'quality'}

local Crafting = {}
Crafting.__index = Crafting

function Crafting.new(actor, vendor, tool, action)
    local self = setmetatable({}, Crafting)
    self.Actor = actor
    self.Vendor = vendor
    self.Tool = tool
    self.Action = action
    self.Revision = actor.Inventory.Revision
    if vendor then
        Operations.Prepare(vendor)
    end

    return self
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

    if not Operations.Craft('Condition', actor, nil, tool, item, false, self.Revision, 0, amount) then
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

local function FindItem(inventory, id)
    for _, item in inventory:GetItems() do
        if item.Id == id then
            return item
        end
    end
end

local function SoulCharge(item)
    if not item or not item.IsValid or item.Soul == '' or not item:IsA('Miscellaneous') then
        return 0
    end

    return Rules.SoulCharge(Records, item)
end

local function Reusable(item)
    return item.Record and string.lower(item.Record.RecordId) == 'misc_soulgem_azura'
end

local function Notify(actor, key)
    local combat = Crime.Combat
    local player = combat.Native.PlayerForActor(actor)

    if player then
        combat.Notifications:FireClient(player, '#{' .. key .. '}')
    end
end

function Crafting:GemPage()
    if self.Actor:GetAttribute('InCombat') then
        Notify(self.Actor, 'sInventoryMessage5')
    elseif SoulCharge(self.Tool) <= 0 then
        Notify(self.Actor, 'sNotifyMessage32')
    else
        return '', {'Recharge', 'Enchant'}, {Anchor = self.Actor.Inventory, SoulChoice = true}
    end

    return nil
end

function Crafting:RechargePage(result, broken)
    local inventory = self.Actor.Inventory
    self.Revision = inventory.Revision

    if self.Tool and (SoulCharge(self.Tool) <= 0 or self.Tool.Parent ~= inventory) then
        self.Tool = nil
    end

    return '', {'Cancel', 'Recharge', 'Select'}, {
        Anchor = inventory, Recharge = true, Tool = if self.Tool then self.Tool.Id else '',
        Result = result, Broken = broken,
    }
end

function Crafting:Recharge(index, fields)
    local actor = self.Actor
    local inventory = actor.Inventory
    local gem = self.Tool
    local current = inventory.Revision == self.Revision and fields and #fields == 1
    local item = current and FindItem(inventory, fields[1])

    if index == 3 and SoulCharge(item) > 0 then
        self.Tool = item
        return self:RechargePage('Selected')
    end

    local maximum = item and Rules.RechargeMaximum(Records, item)
    local charge = SoulCharge(gem)

    if index ~= 2 or not maximum or charge <= 0 or gem.Parent ~= inventory or gem == item then
        return self:RechargePage()
    end

    local combat = Crime.Combat
    local stats = actor.Morrowind.Stats
    local luck = 0.1 * (if stats.Attributes.Luck then stats.Attributes.Luck.Modified else 0)
    local intelligence = math.clamp(0.2 * (if stats.Attributes.Intelligence then stats.Attributes.Intelligence.Modified else 0), 1, 20)

    if luck < 1 or luck > 10 then
        luck = 1
    end

    local skill = if stats.Skills.Enchant then stats.Skills.Enchant.Modified else 0
    local rating = (skill + intelligence + luck) * combat.FatigueTerm(actor)
    local roll = math.random(0, 99)
    local success = roll < rating
    local restored = if success then math.min(maximum, item.Charge + charge * roll / rating) else item.Charge
    local broken = if gem.Count == 1 then gem.Name else nil

    if Operations.Craft('Charge', actor, nil, gem, item, Reusable(gem), self.Revision, 0, 1, restored, nil, not success) then
        combat.Magic:BreakInvisibility(actor)
        combat.Magic:AwardEnchant(actor, 1)
        return self:RechargePage(if success then 'Success' else 'Failure', broken)
    end

    return self:RechargePage()
end

function Crafting:Terms()
    return {
        SelfEnchant = self.Vendor == nil,
        Fatigue = Crime.Combat.FatigueTerm(self.Actor),
        Difference = if self.Trade then self.Difference(self.Trade) or 0 else 0,
        Projectiles = projectilesMultiplier,
    }
end

function Crafting:EnchantPage(refusal, failed)
    local inventory = self.Actor.Inventory
    self.Revision = inventory.Revision
    local data = self:Terms()

    if not self.Vendor then
        data.Anchor = inventory
    end

    data.Enchanting = true
    data.Gold = Crime.CountGold(self.Actor)
    data.Tool = if SoulCharge(self.Tool) > 0 and self.Tool.Parent == inventory then self.Tool.Id else ''
    data.Refusal = refusal
    data.Failed = failed
    data.CanClose = false
    return '', {'Cancel', 'Create'}, data
end

function Crafting:Enchant(fields)
    local actor = self.Actor
    local inventory = actor.Inventory
    local name = fields and fields[1]

    if not name or #fields < 6 or #fields > 13 or self.Revision ~= inventory.Revision then
        return self:EnchantPage('sEnchantmentMenu11')
    elseif not name:find('%S') or #name > 240 or name:find('%c') or not utf8.len(name) then
        return self:EnchantPage('sNotifyMessage10')
    end

    local item = FindItem(inventory, fields[3])
    local gem = FindItem(inventory, fields[4])
    local style = tonumber(fields[5])
    local charge = SoulCharge(gem)

    if charge <= 0 then
        return self:EnchantPage('sNotifyMessage52')
    elseif not Rules.CanEnchant(item) or not table.find(Rules.EnchantStyles(Records, Enum, item, charge), style) then
        return self:EnchantPage('sNotifyMessage11')
    end

    local known = {}

    for _, spell in Operations.Services(actor, self.Vendor or actor, 'Known') do
        table.insert(known, spell.Id)
    end

    local stats = actor.Morrowind.Stats
    local constant = style == Enum.EnchantmentType.ConstantEffect
    local effects = Rules.ReadEffects(Records, stats, known, fields, 6, true, constant)

    if not effects then
        return self:EnchantPage('sEnchantmentMenu11')
    end

    local quote = Rules.EnchantQuote(Records, Enum, effects, item, style, charge, stats, self:Terms())

    if quote.Points > quote.Capacity then
        return self:EnchantPage('sNotifyMessage29')
    elseif quote.Price ~= tonumber(fields[2]) or quote.Price > Crime.CountGold(actor) or quote.Price > 2147483647 then
        return self:EnchantPage('sNotifyMessage18')
    end

    if self.Vendor then
        for _, input in {item, gem} do
            local original = input.Name

            if Crime:Reclaim(actor, self.Vendor, input, 1) then
                self.Trade.Confiscated = true
                local message = Operations.Setting('snotifymessage49') or 'That belongs to me!'
                return (message:gsub('%%s', function() return original end))
            end
        end
    end

    local failed = not self.Vendor and math.random(0, 99) >= quote.Chance
    local enchantment = Records.Enchantments:CreateDraft()
    enchantment.Type = style
    enchantment.Cost = quote.Cost
    enchantment.Charge = quote.Charge

    for _, effect in effects do
        table.insert(enchantment.Effects, effect)
    end

    local collection = if item:IsA('Weapon') then Records.Weapons elseif item:IsA('Armor') then Records.Armor
        elseif item:IsA('Book') then Records.Books else Records.Clothing
    local product = collection:CreateDraft(item.Record)
    product.Name = name
    product.EnchantCapacity = charge / 10

    if item:IsA('Weapon') then
        product.Flags = bit32.bor(item.Record.Flags, 1)
    end

    if not Operations.Craft('Transform', actor, self.Vendor, gem, item, Reusable(gem), self.Revision,
        quote.Price, quote.Count, product, enchantment, failed) then
        return self:EnchantPage('sNotifyMessage11')
    end

    local combat = Crime.Combat
    combat.ActorService:PlaySound3D(actor, if failed then 'Enchant Fail' else 'Enchant Success')

    if failed then
        self.Tool = gem
        return self:EnchantPage('sNotifyMessage34', true)
    end

    if not self.Vendor then
        combat.Magic:AwardEnchant(actor, 3)
    end

    combat.Magic:PublishEffects(actor)
    Notify(actor, 'sEnchantmentMenu12')
    return nil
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

    if not self.Vendor and self.Actor:GetAttribute('InCombat') then
        Notify(self.Actor, 'sInventoryMessage5')
        return nil
    end

    if self.Action == 'Tools' then
        if self.Actor.Inventory.Revision ~= self.Revision or SoulCharge(self.Tool) == 0 then
            return nil
        end

        if index == 1 then
            self.Action = 'Recharge'
            return self:RechargePage()
        elseif index == 2 then
            self.Action = 'Enchant'
            return self:EnchantPage()
        end
    elseif self.Action == 'Recharge' and index ~= 1 then
        return self:Recharge(index, fields)
    elseif self.Action == 'Enchant' and index == 2 then
        return self:Enchant(fields)
    end

    return nil
end

return table.freeze(Crafting)
