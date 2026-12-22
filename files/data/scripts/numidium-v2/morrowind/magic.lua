local Records, Enum, Rules, MagicDetection = ...
local Magic = {}
Magic.__index = Magic

local continuousVfx = 0x20

local vitalEffects = {
    FireDamage = 'Health', FrostDamage = 'Health', ShockDamage = 'Health', Poison = 'Health',
    DamageHealth = 'Health', DamageFatigue = 'Fatigue', DamageMagicka = 'Magicka',
    RestoreHealth = 'Health', RestoreFatigue = 'Fatigue', RestoreMagicka = 'Magicka',
    AbsorbHealth = 'Health', AbsorbFatigue = 'Fatigue', AbsorbMagicka = 'Magicka',
}

function Magic.new(combat, service, simulation)
    local self = setmetatable({}, Magic)
    self.Combat = combat
    self.Native = combat.Native
    self.Service = service
    self.Detection = MagicDetection.new(self.Native, simulation, Records, Enum, Rules)
    self.Initialized = setmetatable({}, {__mode = 'k'})
    self.Offense = setmetatable({}, {__mode = 'k'})
    self.Hit = self.Native.ReplicationService:CreateEvent('Numidium.MagicHit')

    self.Native.Inventory.EquipmentChanged:Connect(function(change)
        self:OnEquipmentChanged(change)
    end)

    local forget = self.Native.ReplicationService:CreateEvent('Numidium.ForgetSpell')
    forget.OnServerEvent:Connect(function(player, id)
        if not player.Actor or type(id) ~= 'string' or id == '' then
            return
        end

        local spell = Records.Spells:Get(id)

        if spell and spell.Type == Enum.SpellType.Spell
            and not Rules.Inherited(Records, player.Actor)[string.lower(spell.RecordId)] then
            service:ForgetSpell(player.Actor, spell)
        end
    end)

    return self
end

local function IsContinuous(id)
    local record = Records.MagicEffects:Get(id)
    return record and bit32.btest(record.Flags or 0, continuousVfx)
end

local function AddContinuousEffects(visuals, source)
    for _, entry in source.Effects do
        if IsContinuous(entry.EffectId) then
            visuals[entry.EffectId] = true
        end
    end
end

-- Only the visible effect IDs are public. Durations, magnitudes and sources stay private.
-- Rebuild on changes so overlapping sources share a loop until the last one expires.
function Magic:PublishVisuals(actor, saved)
    local visuals = {}

    for key, effect in saved or self.Native.Load(actor) do
        if key:match('^Effect') and effect.Remaining > 0 and IsContinuous(effect.Id) then
            visuals[effect.Id] = true
        end
    end

    for _, source in Rules.ConstantEffects(Records, Enum, actor) do
        AddContinuousEffects(visuals, source)
    end

    if actor.ClassName ~= 'Actor' and actor.Record then
        for _, id in actor.Record.Spells or {} do
            local spell = Records.Spells:Get(id)

            if spell and spell.Type == Enum.SpellType.Ability then
                AddContinuousEffects(visuals, spell)
            end
        end
    end

    local ids = {}

    for id in visuals do
        table.insert(ids, id)
    end

    table.sort(ids)
    local value = if #ids > 0 then table.concat(ids, ' ') else nil

    if actor:GetAttribute('LoopingMagicEffects') ~= value then
        actor:SetAttribute('LoopingMagicEffects', value, true)
    end
end

function Magic:OnEquipmentChanged(change)
    local actor = change.Actor
    local record = change.Item and change.Item.Record
    local enchantment = record and record.Enchantment

    if change.Action == 'Equip' and enchantment and enchantment.Type == Enum.EnchantmentType.ConstantEffect then
        for _, effect in enchantment.Effects do
            self.Hit:FireAllClients(actor, effect.EffectId)
        end
    end

    self:PublishVisuals(actor)
end

local function AbilityBonuses(inherited)
    local bonuses = {}

    for id in inherited do
        local spell = Records.Spells:Get(id)

        if not spell or spell.Type ~= Enum.SpellType.Ability then
            continue
        end

        for _, effect in spell.Effects do
            local key = effect.EffectId
            local amount = effect.Min or 0

            if key == 'FortifyAttribute' or key == 'DrainAttribute' then
                key = effect.AttributeId
                amount *= if effect.EffectId == 'DrainAttribute' then -1 else 1
            elseif key == 'FortifySkill' or key == 'DrainSkill' then
                key = effect.SkillId
                amount *= if effect.EffectId == 'DrainSkill' then -1 else 1
            end

            if key and key ~= '' then
                bonuses[key] = (bonuses[key] or 0) + amount
            end
        end
    end

    return bonuses
end

function Magic:ApplyAbilities(actor, inherited, restored)
    local stats = actor.Morrowind.Stats
    local attributes = stats.Attributes
    local bonus = AbilityBonuses(inherited)
    local base = Records.GameSettings:Get('fPCbaseMagickaMult')
    local multiplier = (if base then base.Value else 1) + (bonus.FortifyMaximumMagicka or 0) / 10

    if not attributes.Strength or not attributes.Endurance then
        return
    end

    for id, amount in bonus do
        local stat = attributes[id] or stats.Skills[id]

        if stat then
            actor:SetAttribute(id, stat.Modified + amount, true)
        elseif string.match(id, '^Resist') or string.match(id, '^Weakness') or id == 'SpellAbsorption' or id == 'Reflect' then
            actor:SetAttribute(id, (actor:GetAttribute(id) or 0) + amount, true)
        end
    end

    local values = {
        Health = math.floor((attributes.Strength.Base + attributes.Endurance.Base) / 2),
        Magicka = math.floor(attributes.Intelligence.Modified * multiplier),
        Fatigue = attributes.Strength.Modified + attributes.Endurance.Modified
            + attributes.Agility.Modified + attributes.Willpower.Modified,
    }

    for name, value in values do
        local maximum = math.max(1, value + (bonus['Fortify' .. name] or 0) - (bonus['Drain' .. name] or 0))
        local current = if restored then math.min(maximum, actor:GetAttribute(name)) else maximum

        actor:SetAttribute('Max' .. name, maximum, true)
        actor:SetAttribute(name, current, name ~= 'Fatigue')
    end

    self.Combat:SaveVitals(actor, true)
end

-- Placed actors keep their authored vitals. Only the player uses the chargen formulas.
function Magic:InitializeActor(actor)
    local record = actor.Record

    if not record or not actor.Morrowind then
        return
    end

    local inherited = Rules.Inherited(Records, actor)
    local spells = record.Spells or {}

    for _, id in spells do
        inherited[string.lower(id)] = true
    end

    for id, amount in AbilityBonuses(inherited) do
        if id:match('^Resist') or id:match('^Weakness') or id == 'Reflect' or id == 'SpellAbsorption'
            or id == 'Chameleon' or id == 'Sanctuary' or id == 'Invisibility' then
            actor:SetAttribute(id, amount, true)
        end
    end

    for _, id in spells do
        local spell = Records.Spells:Get(id)

        if not spell or spell.Type ~= Enum.SpellType.Spell then
            continue
        end

        local offensive, touch = false, false

        for _, effect in spell.Effects do
            local data = Records.MagicEffects:Get(effect.EffectId)
            touch = touch or effect.Range == 1

            if effect.Range ~= 0 and data and bit32.btest(data.Flags, 0x10) then
                offensive = true
            end
        end

        if offensive then
            self.Offense[actor] = self.Offense[actor] or {}
            table.insert(self.Offense[actor], {Spell = spell, Touch = touch})
        end
    end
end

function Magic:TryOffensiveSpell(actor, target)
    local spells = self.Offense[actor]
    local combat = self.Combat

    if not spells or actor:GetAttribute('PlayerMagicDisabled') or actor:GetAttribute('Fatigue') <= 0
        or not combat.Targeting.IsFacing(actor, target, math.rad(5))
        or self.Native.Load(actor).Cooldown or not combat.HasLineOfSight(actor, target) then
        return false
    end

    local active = {}
    local caster = self.Native.Identity(actor)

    for key, effect in self.Native.Load(target) do
        if key:match('^Effect') and effect.SpellId and effect.Caster == caster then
            active[effect.SpellId] = true
        end
    end

    local best, score = nil, 0

    for _, option in spells do
        local spell = option.Spell

        if active[spell.RecordId] or (option.Touch and combat.Targeting:Touch(actor, target) ~= target) then
            continue
        end

        local cost, chance = Rules.CastChance(Records, actor, spell)
        local rating = math.max(1, cost) * chance

        if rating > score then
            best, score = option, rating
        end
    end

    return best ~= nil and combat.Attacks:BeginCast(actor, target, best.Spell.RecordId, best.Touch)
end

function Magic:InitializeSpellbook(actor)
    if self.Initialized[actor] or not actor.Inventory or not actor:GetAttribute('BirthSign')
        or actor:GetAttribute('InventoryMenuEnabled') == false then
        return
    end

    if not actor.Morrowind then
        return
    end

    local inherited = Rules.Inherited(Records, actor)
    local previous = self.Native.Load(actor, 'StartingMagic')

    self:PublishVisuals(actor)

    if previous.Granted then
        self:ApplyAbilities(actor, inherited, true)
        self.Initialized[actor] = true
        return
    end

    for id in inherited do
        local spell = Records.Spells:Get(id)

        if spell and (spell.Type == Enum.SpellType.Power or spell.Type == Enum.SpellType.Spell) then
            self.Service:LearnSpell(actor, spell)
        end
    end

    local starting, count = Rules.StartingSpells(Records, actor.Morrowind.Stats, inherited)

    for index = 1, count do
        self.Service:LearnSpell(actor, starting[index].Spell)
    end

    self:ApplyAbilities(actor, inherited, false)
    self.Initialized[actor] = true
    self.Native.Save(actor, 'StartingMagic', {Granted = true}, true)
end

function Magic:MaximumCharge(item)
    local enchantment = item.Record and item.Record.Enchantment

    if enchantment and (enchantment.Type == 1 or enchantment.Type == 2) then
        return Rules.MaximumCharge(Records, enchantment)
    end
end

function Magic:HasStuntedMagicka(actor)
    for id in Rules.Inherited(Records, actor) do
        local spell = Records.Spells:Get(id)

        if spell and spell.Type == Enum.SpellType.Ability then
            for _, effect in spell.Effects do
                if effect.EffectId == 'StuntedMagicka' then
                    return true
                end
            end
        end
    end

    return false
end

function Magic:SpendCharge(item, charge, consume)
    local enchantment = item.Record and item.Record.Enchantment
    local maximum = enchantment and Rules.MaximumCharge(Records, enchantment)

    return self.Native.Spend(item, 0, charge, consume, maximum)
end

function Magic:UsePower(actor, id)
    local date = self.Native.TimeService:GetTime()
    local now = date.DaysPassed * 24 + date.Hour
    local uses = self.Native.Load(actor, 'PowerUses')

    if not Rules.PowerAvailable(uses[id], date) then
        return false
    end

    uses[id] = now
    self.Native.Save(actor, 'PowerUses', uses, true)
    return true
end

function Magic:ApplyLock(caster, target, effect, magnitude)
    if target:GetAttribute('Organic') or target:GetAttribute('Scripted') then
        return
    end

    local level = target:GetAttribute('LockLevel') or 0

    if effect.Id == 'Open' and target:GetAttribute('Locked') then
        if caster and (target:GetAttribute('Owner') or '') ~= '' then
            self.Combat.Crime:ReportUnlock(caster, target)
        end

        if magnitude >= level then
            target:SetAttribute('Locked', false, true)
            target:SetAttribute('LockLevel', 0, true)
        end
    elseif effect.Id == 'Lock' and magnitude > level then
        target:SetAttribute('Locked', true, true)
        target:SetAttribute('LockLevel', magnitude, true)
    end
end

function Magic:ApplyVital(caster, target, effect, seconds)
    local stat = vitalEffects[effect.Id]
    local magnitude = effect.Power * seconds
    local delta = if effect.Id:match('^Restore') then magnitude else -magnitude

    local change = self.Combat:Change(target, stat, delta, caster, effect.Remaining == nil)

    if caster and effect.Id:match('^Absorb') and caster ~= target then
        self.Combat:Change(caster, stat, -change, caster, effect.Remaining == nil)
    end
end

function Magic:Modify(target, effect, sign)
    local stat = effect.Stat

    if stat == '' then
        stat = effect.Id

        if stat ~= 'FortifyAttack' then
            stat = stat:match('^Fortify(.+)') or stat:match('^Drain(.+)') or stat
        end
    end

    local previous = target:GetAttribute(stat)
    local base = previous or self.Native.Stats(target)[stat] or 0
    local drain = effect.Id:match('^Drain') or effect.Id:match('^Absorb') or effect.Id:match('^Damage')
    local amount = if drain then -effect.Power else effect.Power

    target:SetAttribute(stat, base + sign * amount, true)
end

function Magic:Inflict(caster, target, effect, reflected)
    if not target:IsA('Actor') then
        self:ApplyLock(caster, target, effect, effect.Power)
        return
    end

    if target:GetAttribute('Dead') or target:GetAttribute('Disabled') then
        return
    end

    if effect.Harmful and caster and caster ~= target then
        -- Reflection returns the original effect without initiating a counterattack.
        if not reflected then
            self.Combat:OnAttack(caster, target)

            if not effect.Unreflectable and math.random(100) <= (target:GetAttribute('Reflect') or 0) then
                self:Inflict(target, caster, effect, true)
                return
            end
        end

        local resistance = target:GetAttribute(effect.Resistance or 'ResistMagicka') or 0
        local weakness = target:GetAttribute(effect.Weakness or 'WeaknessToMagicka') or 0

        effect.Power *= math.clamp(1 + (weakness - resistance) / 100, 0, 10)
    end

    if effect.Power <= 0 then
        return
    end

    if effect.Harmful or effect.Id == 'RestoreHealth' then
        self.Combat:ReportOutcome(caster, target, if effect.Harmful then 'HarmfulSpell' else 'Heal')
    end

    if effect.Id == 'Mark' or effect.Id == 'Recall' then
        self.Detection:ApplyTravelEffect(target, effect.Id)
    elseif effect.Duration <= 0 and vitalEffects[effect.Id] then
        self:ApplyVital(caster, target, effect, 1)
    elseif effect.Id == 'Dispel' or effect.Id == 'CurePoison' then
        for key, active in self.Native.Load(target) do
            if key:match('^Effect') and (effect.Id == 'Dispel' or active.Id == 'Poison') then
                self:Remove(target, key, active)
            end
        end
    else
        local key = self.Combat:FreeSlot(target, 'Effect')

        if not key then
            return
        end

        effect.Remaining = math.max(1, effect.Duration)
        effect.Caster = if caster then self.Native.Identity(caster) else nil

        if not vitalEffects[effect.Id] then
            effect.Modifier = true
            self:Modify(target, effect, 1)
        end

        self.Native.Save(target, key, effect, true)

        if IsContinuous(effect.Id) then
            self:PublishVisuals(target)
        end
    end

    -- Emit once after protection checks, never on subsequent damage ticks or save restoration.
    self.Hit:FireAllClients(target, effect.Id)

    if not target:GetAttribute('Dead') then
        self.Combat:Notify(target, 'Magic')
    end
end

function Magic:Remove(target, key, effect)
    if not vitalEffects[effect.Id] then
        self:Modify(target, effect, -1)
    end

    self.Native.Save(target, key, nil, true)

    if IsContinuous(effect.Id) then
        self:PublishVisuals(target)
    end
end

function Magic:Tick(target, key, effect, delta)
    local caster = self.Combat.ById[effect.Caster]

    if vitalEffects[effect.Id] then
        self:ApplyVital(caster, target, effect, math.min(delta, effect.Remaining))
    end

    effect.Remaining -= delta

    if effect.Remaining <= 0 then
        self:Remove(target, key, effect)
    else
        self.Native.Save(target, key, effect, false)
    end
end

function Magic:Impact(caster, target, effect)
    if effect.Area > 0 then
        for _, bystander in self.Combat.Actors do
            if bystander ~= target and bystander.Parent == target.Parent
                and (not caster or self.Native.CanInteract(caster, bystander))
                and self.Combat.Distance(target, bystander) <= effect.Area * 22
                and self.Combat.HasLineOfSight(target, bystander) then
                self:Inflict(caster, bystander, table.clone(effect))
            end
        end
    end

    self:Inflict(caster, target, effect)
end

local function CanReceive(target, effect)
    if not target or not target.IsValid or target:GetAttribute('Disabled') then
        return false
    end

    if effect.Id == 'Open' or effect.Id == 'Lock' then
        return target:IsA('Container') or target:IsA('Door')
    end

    return target:IsA('Actor') and not target:GetAttribute('Dead')
end

function Magic:Absorbed(actor, target, roll, cost)
    if not roll or actor == target or not target:IsA('Actor') or roll > (target:GetAttribute('SpellAbsorption') or 0) then
        return false
    end

    if cost then
        self.Combat:Change(target, 'Magicka', cost, actor)
    end

    return true
end

function Magic:ProjectileImpact(actor, target, effect)
    if CanReceive(target, effect) and not self:Absorbed(actor, target, effect.AbsorptionRoll, effect.AbsorptionCost) then
        self:Impact(actor, target, effect)
    end
end

function Magic:Launch(actor, target, source, action)
    local roll = if action == 'Cast' then math.random(100) else nil
    local cost = source.Cost

    for _, effect in source.Effects do
        local low = math.clamp(effect.Min, 0, 100000)
        local high = math.clamp(effect.Max, low, 100000)

        effect.Power = math.max(1, math.random(low, high))
        effect.Source = source.Name
        effect.SpellId = source.SpellId

        if effect.Range == 0 or action == 'Consume' then
            self:Impact(actor, actor, effect)
        elseif effect.Range == 2 and action ~= 'Strike' then
            effect.AbsorptionRoll = roll
            effect.AbsorptionCost = cost
            self.Combat:Launch(actor, target, effect, 1000)
            cost = nil
        else
            if not self:Absorbed(actor, target, roll, cost) then
                self:Impact(actor, target, effect)
            end

            cost = nil
        end
    end
end

function Magic:Cast(actor, target, action, id)
    local combat = self.Combat
    local source = self.Native.Source(actor, action, id)

    if not source or #source.Effects == 0 then
        return false
    end

    local school = source.Effects[1].School or 'Mysticism'
    local touched = nil

    for _, effect in source.Effects do
        if effect.Range == 1 and action ~= 'Consume' then
            touched = touched or combat.Targeting:Touch(actor, target)

            if not CanReceive(touched, effect) then
                return false
            end
        end
    end

    local cost = math.clamp(source.Cost, 0, 1000000)
    local enchantmentId

    if action == 'Cast' then
        local spell = Records.Spells:Get(id)
        local chance = 2 * combat:Stat(actor, school) + combat:Stat(actor, 'Willpower') / 5
            + combat:Stat(actor, 'Luck') / 10 - cost - (actor:GetAttribute('Sound') or 0)

        if spell and actor.Morrowind then
            source.Name = spell.Name
            source.SpellId = spell.RecordId
            cost, chance, school = Rules.CastChance(Records, actor, spell)
            source.Cost = cost
        end

        local freeCast = actor:GetAttribute('GodMode') == true

        if source.Type == Enum.SpellType.Power then
            if not self:UsePower(actor, id) then
                return false
            end
        else
            if source.Type ~= Enum.SpellType.Spell then
                return false
            end

            if freeCast then
                chance = 100
            elseif (actor:GetAttribute('Silence') or 0) > 0 or actor:GetAttribute('Magicka') < cost then
                return false
            else
                combat:Change(actor, 'Magicka', -cost, actor)
            end

            if math.random() * 100 >= chance then
                combat:Notify(actor, 'Failed')
                return true
            end

            combat.Progression:Use(actor, school, 1)
        end
    elseif action == 'Enchantment' then
        if source.Type ~= 2 and source.Type ~= 0 then
            return false
        end

        source.Name = source.Item.Name
        local skill = actor:GetAttribute('Enchant') or self.Native.Stats(actor).Enchant or 10
        local enchantment = source.Item.Record and source.Item.Record.Enchantment

        if enchantment then
            enchantmentId = enchantment.RecordId
            cost = Rules.EnchantmentCost(Records, enchantment)
        end

        local charge = if source.Type == 0 then 0 else Rules.Charge(cost, skill)

        if not self:SpendCharge(source.Item, charge, source.Type == 0) then
            return false
        end

        combat.Progression:Use(actor, 'Enchant', 1)
    end

    if source.Item and not source.Name then
        source.Name = source.Item.Name
    end

    self:Launch(actor, touched or target, source, action)
    return true, enchantmentId
end

return Magic
