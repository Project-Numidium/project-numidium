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
    self.Worn = setmetatable({}, {__mode = 'k'})
    self.DirtyGear = setmetatable({}, {__mode = 'k'})
    self.Selections = setmetatable({}, {__mode = 'k'})
    self.NextPowerNotice = setmetatable({}, {__mode = 'k'})
    self.Records = Records
    self.Rules = Rules
    self.Hit = self.Native.ReplicationService:CreateEvent('Numidium.MagicHit')

    self.Native.Inventory.EquipmentChanged:Connect(function(change)
        self:OnEquipmentChanged(change)
    end)

    local selection = self.Native.ReplicationService:CreateEvent('Numidium.MagicSelection')
    selection.OnServerEvent:Connect(function(player, id, item)
        local actor = player.Actor

        if not actor or type(id) ~= 'string' or #id > 384 or type(item) ~= 'boolean' then
            return
        end

        -- Keep only the identity. Source verifies ownership again after inventory or spellbook changes.
        local kind = if item then 'Enchantment' else 'Cast'
        self.Selections[actor] = nil

        if id ~= '' and self:SelectionSource(actor, kind, id) then
            self.Selections[actor] = {Kind = kind, Source = id}
        end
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

function Magic:SelectionSource(actor, kind, id)
    local source = self.Native.Source(actor, kind, id)

    if source and kind == 'Cast' then
        if source.Type == Enum.SpellType.Spell or source.Type == Enum.SpellType.Power then
            return source
        end
    elseif source and (source.Type == 0 or source.Type == 2) then
        return source
    end

    return nil
end

function Magic:SelectedSpeed(actor)
    local selection = self.Selections[actor]
    local source = selection and self:SelectionSource(actor, selection.Kind, selection.Source)

    if source then
        for _, effect in source.Effects do
            if effect.Range == 2 then
                local data = Records.MagicEffects:Get(effect.Id)
                return if data then data.Speed or 1 else 1
            end
        end
    end

    return 1
end

local function IsContinuous(id)
    local record = Records.MagicEffects:Get(id)
    return record and bit32.btest(record.Flags or 0, continuousVfx)
end

local function CollectConstantEffects(visuals, source)
    local telekinesis = 0

    for _, entry in source.Effects do
        if entry.EffectId == 'Telekinesis' then
            telekinesis += entry.Min or 0
        end

        if IsContinuous(entry.EffectId) then
            visuals[entry.EffectId] = true
        end
    end

    return telekinesis
end

-- Timed modifiers are applied and removed by Modify. Equipment and abilities
-- are rebuilt separately so changing gear never removes an active spell.
-- Rebuild on changes so overlapping sources share a loop until the last one expires.
function Magic:PublishEffects(actor, saved)
    local visuals = {}
    local constantTelekinesis = 0

    for key, effect in saved or self.Native.Load(actor) do
        if key:match('^Effect') and effect.Remaining > 0 and IsContinuous(effect.Id) then
            visuals[effect.Id] = true
        end
    end

    for _, source in Rules.ConstantEffects(Records, Enum, actor) do
        constantTelekinesis += CollectConstantEffects(visuals, source)
    end

    if actor.ClassName ~= 'Actor' and actor.Record then
        for _, id in actor.Record.Spells or {} do
            local spell = Records.Spells:Get(id)

            if spell and spell.Type == Enum.SpellType.Ability then
                constantTelekinesis += CollectConstantEffects(visuals, spell)
            end
        end
    end

    if (actor:GetAttribute('ConstantTelekinesis') or 0) ~= constantTelekinesis then
        actor:SetAttribute('ConstantTelekinesis', constantTelekinesis, true)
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
    self.DirtyGear[actor] = true
    local record = change.Item and change.Item.Record
    local enchantment = record and record.Enchantment

    if change.Action == 'Equip' and enchantment and enchantment.Type == Enum.EnchantmentType.ConstantEffect then
        for _, effect in enchantment.Effects do
            self.Hit:FireAllClients(actor, effect.EffectId)
        end
    end

    self:PublishEffects(actor)
end

function Magic:AwardEnchant(actor, usage)
    if actor.ClassName == 'Actor' then
        local skill = Records.Skills:Get('Enchant')
        self.Combat.Progression:Use(actor, 'Enchant', 1, false, if skill then skill.UseValues[usage] else nil)
    end
end

local function RollPower(effect)
    local low = math.clamp(effect.Min, 0, 100000)
    local high = math.clamp(effect.Max, low, 100000)
    return math.max(1, math.random(low, high))
end

-- A worn effect lives until its slot changes. Keep rolls across loads, without
-- counting them as timed spells or rerolling when unrelated equipment changes.
function Magic:UpdateEquipment(actor, delta)
    local active = self.Worn[actor]

    if not active or self.DirtyGear[actor] then
        local initial = not active
        active = active or {}
        self.Worn[actor] = active
        self.DirtyGear[actor] = nil
        local pending = {}
        local gear = actor.Equipment

        if gear then
            for slot, record in gear:GetRecords() do
                local enchantment = record.Enchantment

                if enchantment and enchantment.Type == Enum.EnchantmentType.ConstantEffect then
                    for index, entry in enchantment.Effects do
                        local key = 'Worn/' .. slot .. '/' .. index
                        pending[key] = {Record = record.RecordId, Entry = entry}
                    end
                end
            end
        end

        for key, effect in active do
            if pending[key] and pending[key].Record == effect.Record then
                pending[key] = nil
            else
                self.Combat.AI.Effects:Remove(actor, effect)
                self.Native.Save(actor, key, nil, false)
                active[key] = nil
            end
        end

        for key, source in pending do
            local entry = source.Entry
            local id = entry.EffectId

            -- Reach and detection already combine worn and inherited sources.
            if id == 'Telekinesis' or id:match('^Detect') then
                continue
            end

            local effect = if initial then self.Native.Load(actor, key) else {}
            local restored = effect.Record == source.Record and effect.Id == id

            if not restored then
                effect = {
                    Record = source.Record, Id = id, Power = RollPower(entry),
                    Stat = if entry.SkillId ~= '' then entry.SkillId else entry.AttributeId,
                }
            end

            if vitalEffects[id] or (restored and (effect.Summon or effect.BoundItem))
                or self.Combat.AI.Effects:Apply(actor, effect) then
                active[key] = effect
                self.Native.Save(actor, key, effect, false)
            end
        end
    end

    if not actor:GetAttribute('Dead') then
        for _, effect in active do
            if vitalEffects[effect.Id] then
                self:ApplyVital(actor, actor, effect, delta)
            elseif effect.Wear then
                self.Combat.AI.Effects:Wear(actor, effect, delta)
            end
        end
    end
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

local function VitalValues(attributes, bonus)
    local base = Records.GameSettings:Get('fPCbaseMagickaMult')
    local multiplier = (if base then base.Value else 1) + (bonus.FortifyMaximumMagicka or 0) / 10

    return {
        Health = math.floor((attributes.Strength.Base + attributes.Endurance.Base) / 2),
        Magicka = math.floor(attributes.Intelligence.Modified * multiplier),
        Fatigue = attributes.Strength.Modified + attributes.Endurance.Modified
            + attributes.Agility.Modified + attributes.Willpower.Modified,
    }
end

local function SetMovementEffect(actor, id, magnitude)
    actor:SetAttribute(id, magnitude, true)
    if id == 'SlowFall' then
        local scale = 1 - math.clamp(magnitude * 0.005, 0, 1)
        actor:SetAttribute('DescentScale', if scale < 1 then scale else nil, true)
    elseif id == 'Levitate' and actor.ClassName ~= 'Actor' then
        if magnitude > 0 and not actor:GetAttribute('Flying') then
            actor:SetAttribute('Levitating', true)
            actor:SetAttribute('Flying', true, true)
        elseif magnitude <= 0 and actor:GetAttribute('Levitating') then
            actor:SetAttribute('Flying', nil, true)
            actor:SetAttribute('Levitating', nil)
        end
    end
end

function Magic:ApplyAbilities(actor, inherited, restored)
    local stats = actor.Morrowind.Stats
    local attributes = stats.Attributes
    local bonus = AbilityBonuses(inherited)

    if not attributes.Strength or not attributes.Endurance then
        return
    end

    for id, amount in bonus do
        local stat = attributes[id] or stats.Skills[id]

        if stat then
            actor:SetAttribute(id, stat.Modified + amount, true)
        elseif id == 'Jump' or id == 'SlowFall' or id == 'Levitate' then
            SetMovementEffect(actor, id, (actor:GetAttribute(id) or 0) + amount)
        elseif id:match('Shield$') or id:match('^Resist') or id:match('^Weakness') or id == 'SpellAbsorption' or id == 'Reflect' then
            actor:SetAttribute(id, (actor:GetAttribute(id) or 0) + amount, true)
        end
    end

    self:UpdateVitals(actor, bonus, restored)
end

function Magic:UpdateVitals(actor, bonus, restored, gains)
    local values = VitalValues(actor.Morrowind.Stats.Attributes, bonus)
    local limits = self.Native.Load(actor, 'VitalLimits')

    for name, value in values do
        if gains and not gains[name] then
            continue
        end

        local maximum = limits[name] or math.max(1, value + (bonus['Fortify' .. name] or 0) - (bonus['Drain' .. name] or 0))
        local current = if restored then math.min(maximum, actor:GetAttribute(name)) else maximum

        if gains then
            current = maximum * actor:GetAttribute(name) / actor:GetAttribute('Max' .. name)
        end

        actor:SetAttribute('Max' .. name, maximum, true)
        actor:SetAttribute(name, current, name ~= 'Fatigue')
    end

    self.Combat:SaveVitals(actor, true)
end

function Magic:ApplyLevelGains(actor, healthGain, gains)
    -- Health grows from the previous maximum, even when Strength or Endurance changed.
    local limits = self.Native.Load(actor, 'VitalLimits')
    limits.Health = actor:GetAttribute('MaxHealth') + healthGain
    self.Native.Save(actor, 'VitalLimits', limits, true)
    actor:SetAttribute('MaxHealth', limits.Health, true)
    actor:SetAttribute('Health', math.max(1, actor:GetAttribute('Health') + healthGain), true)

    local bonus = AbilityBonuses(Rules.Inherited(Records, actor))
    self:UpdateVitals(actor, bonus, true, {
        Magicka = gains.Intelligence,
        Fatigue = gains.Strength or gains.Endurance or gains.Agility or gains.Willpower,
    })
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
        if id == 'Jump' or id == 'SlowFall' or id == 'Levitate' then
            SetMovementEffect(actor, id, amount)
        elseif id:match('Shield$') or id:match('^Resist') or id:match('^Weakness') or id == 'Reflect' or id == 'SpellAbsorption'
            or id == 'Chameleon' or id == 'Sanctuary' or id == 'Invisibility' then
            actor:SetAttribute(id, amount, true)
        end
    end
end

function Magic:BreakInvisibility(actor)
    for key, active in self.Native.Load(actor) do
        if key:match('^Effect') and active.Id == 'Invisibility' then
            self:Remove(actor, key, active)
        end
    end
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

    self:PublishEffects(actor)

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

function Magic:ChargeCost(actor, item, fallback)
    local skill = self.Combat:Skill(actor, 'Enchant', 10)
    local enchantment = item.Record and item.Record.Enchantment
    local cost = if enchantment then Rules.EnchantmentCost(Records, enchantment) else fallback

    return Rules.Charge(cost, skill)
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

    local immediate = effect.Remaining == nil and not effect.Record
    local change

    if stat == 'Health' and delta < 0 then
        change = -self.Combat:ApplyDamage(target, -delta, caster, true, immediate)
    else
        change = self.Combat:Change(target, stat, delta, caster, immediate)
    end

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

    if stat == 'SlowFall' or stat == 'Levitate' then
        SetMovementEffect(target, stat, base + sign * amount)
    else
        target:SetAttribute(stat, base + sign * amount, true)
    end
end

function Magic.ResistanceMultiplier(target, effect)
    local resistance = target:GetAttribute(effect.Resistance or 'ResistMagicka') or 0
    local weakness = target:GetAttribute(effect.Weakness or 'WeaknessToMagicka') or 0

    return math.clamp(1 + (weakness - resistance) / 100, 0, 10)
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

        effect.Power *= Magic.ResistanceMultiplier(target, effect)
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
    elseif effect.Id == 'Dispel' or effect.Id == 'CurePoison' or effect.Id == 'CureParalyzation' then
        for key, active in self.Native.Load(target) do
            if key:match('^Effect') and ((effect.Id == 'Dispel' and math.random(100) <= effect.Power)
                or (effect.Id == 'CurePoison' and active.Id == 'Poison')
                or (effect.Id == 'CureParalyzation' and active.Id == 'Paralyze')) then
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

        if not vitalEffects[effect.Id] and not self.Combat.AI.Effects:Apply(target, effect) then
            return
        end

        self.Native.Save(target, key, effect, true)

        if IsContinuous(effect.Id) then
            self:PublishEffects(target)
        end
    end

    -- Emit once after protection checks, never on subsequent damage ticks or save restoration.
    self.Hit:FireAllClients(target, effect.Id)

    if not target:GetAttribute('Dead') then
        self.Combat:Notify(target, 'Magic')
    end
end

function Magic:Remove(target, key, effect)
    self.Combat.AI.Effects:Remove(target, effect)

    self.Native.Save(target, key, nil, true)

    if IsContinuous(effect.Id) then
        self:PublishEffects(target)
    end
end

function Magic:Tick(target, key, effect, delta)
    local caster = self.Combat.ById[effect.Caster]

    if vitalEffects[effect.Id] then
        self:ApplyVital(caster, target, effect, math.min(delta, effect.Remaining))
    end

    if effect.Wear then
        self.Combat.AI.Effects:Wear(target, effect, math.min(delta, effect.Remaining))
    end

    if (effect.Summon or effect.BoundItem) and target:GetAttribute('Dead') then
        effect.Remaining = 0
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

-- Explosions are centered on the contact point, including terrain and water.
-- The caster and direct victim are excluded from the secondary application.
function Magic:Detonate(actor, target, effect, flight)
    if effect.Area <= 0 then
        return
    end

    local origin = self.Native.Vector3.new(flight.X, flight.Y, flight.Z)
    flight.Areas = (flight.Areas or '') .. effect.Id .. ':' .. effect.Area .. ','

    for _, other in self.Combat.Actors do
        if other ~= actor and other ~= target and CanReceive(other, effect)
            and (origin - other.Position).Magnitude <= effect.Area * 22 and self.Native.CanInteract(actor, other) then
            self:Inflict(actor, other, table.clone(effect))
        end
    end
end

function Magic:ProjectileImpact(actor, target, flight)
    local effects = {}

    if flight.EffectCount then
        for index = 1, flight.EffectCount do
            effects[index] = {}
        end

        for key, value in flight do
            local index, field = key:match('^(%d+)/(.+)$')

            if index then
                effects[tonumber(index)][field] = value
            end
        end
    else
        -- Older saves held a separate missile per effect.
        effects[1] = table.clone(flight)
        effects[1].Normal = nil
    end

    local absorbed = target and self:Absorbed(actor, target, flight.AbsorptionRoll, flight.AbsorptionCost)

    for _, effect in effects do
        self:Detonate(actor, target, effect, flight)

        if not absorbed and CanReceive(target, effect) then
            self:Inflict(actor, target, effect)
        end
    end
end

function Magic:BoltSpeed(actor, source)
    local speed = 0

    for _, entry in source.Effects do
        local data = Records.MagicEffects:Get(entry.Id)
        speed += if data then data.Speed or 1 else 1
    end

    local raceId = actor:GetAttribute('Race') or (actor.Morrowind and actor.Morrowind.RaceId)
    local race = raceId and Records.Races:Get(raceId)

    if race and not actor:IsA('Creature') then
        local female = actor:GetAttribute('Female')
        if female == nil and actor.Record then
            female = actor.Record.IsFemale
        end

        speed *= if female then race.FemaleWeight else race.MaleWeight
    end

    return math.max(1, speed / #source.Effects * (self.Combat.Settings.ftargetspellmaxspeed or 1000))
end

function Magic:Launch(actor, target, source, action, impact, touched)
    local roll = if action == 'Cast' then math.random(100) else nil
    local cost = source.Cost
    local missile
    local ids = {}

    for _, effect in source.Effects do
        effect.Power = RollPower(effect)
        effect.Source = source.Name
        effect.SpellId = source.SpellId

        if action == 'ProjectileStrike' then
            self:Detonate(actor, target, effect, impact)

            if CanReceive(target, effect) then
                self:Inflict(actor, target, effect)
            end
        elseif effect.Range == 0 or action == 'Consume' then
            self:Impact(actor, actor, effect)
        elseif effect.Range == 2 and action ~= 'Strike' then
            -- One trajectory and absorption roll for all target effects. Saved
            -- mechanics are scalar maps, so namespace the fields by effect index.
            missile = missile or { AbsorptionRoll = roll, AbsorptionCost = cost }
            table.insert(ids, effect.Id)

            for field, value in effect do
                missile[#ids .. '/' .. field] = value
            end

            cost = nil
        else
            -- A touch miss must not swallow self effects or redirect a target bolt.
            local recipient = if action == 'Strike' then target else touched

            if CanReceive(recipient, effect) then
                if not self:Absorbed(actor, recipient, roll, cost) then
                    self:Impact(actor, recipient, effect)
                end

                cost = nil
            end
        end
    end

    if missile then
        missile.EffectCount = #ids
        missile.Visual = table.concat(ids, ',')
        local effect = Records.MagicEffects:Get(ids[1])
        local bolt = effect and Records.Weapons:Get(if effect.BoltId == '' then 'VFX_DefaultBolt' else effect.BoltId)
        local physics = actor.Parent.Physics
        local half = physics and bolt and physics:GetCollisionHalfExtents(bolt.Model)
        missile.Radius = if half then half.Magnitude * 0.5 else 1
        self.Combat:Launch(actor, target, missile, self:BoltSpeed(actor, source))
    end
end

function Magic:CastMessage(actor, message)
    local player = self.Native.PlayerForActor(actor)

    if player then
        self.Combat.Notifications:FireClient(player, message)
    end
end

-- Lock the chosen spell and pay once at wind-up. The target, aim and success
-- roll are deliberately left open until the animation's release key.
function Magic:StartSpell(actor, id)
    local source = self:SelectionSource(actor, 'Cast', id)

    if not source or #source.Effects == 0 then
        return
    end

    local spell = Records.Spells:Get(id)
    source.SpellId = id

    if spell and actor.Morrowind then
        source.Name = spell.Name
        source.SpellId = spell.RecordId
        source.Cost = Rules.CastChance(Records, actor, spell)
    end

    local cost = math.clamp(source.Cost, 0, 1000000)
    local free = actor:GetAttribute('GodMode') == true

    if not free and actor:GetAttribute('Magicka') < cost then
        self:BreakInvisibility(actor)
        self:CastMessage(actor, '#{sMagicInsufficientSP}')
        source.Fizzle = true
        return source
    end

    if source.Type == Enum.SpellType.Power then
        local date = self.Native.TimeService:GetTime()

        if not Rules.PowerAvailable(self.Native.Load(actor, 'PowerUses')[source.SpellId], date) then
            -- Holding Use repeats requests even though a spent power has no animation.
            if date.SimulationSeconds >= (self.NextPowerNotice[actor] or 0) then
                self.NextPowerNotice[actor] = date.SimulationSeconds + 1
                self:CastMessage(actor, '#{sPowerAlreadyUsed}')
            end

            return
        end
    end

    if not free and cost > 0 then
        local settings = self.Combat.Settings
        local load = math.clamp(actor:GetAttribute('Encumbrance') or 0, 0, 1)
        local fatigue = cost * ((settings.ffatiguespellbase or 0) + load * (settings.ffatiguespellmult or 0))

        self.Combat:Change(actor, 'Magicka', -cost, actor)

        if fatigue ~= 0 then
            self.Combat:Change(actor, 'Fatigue', -fatigue, actor)
        end
    end

    self:BreakInvisibility(actor)
    return source
end

function Magic:TouchTarget(actor, target, source)
    for _, effect in source.Effects do
        if effect.Range == 1 then
            return self.Combat.Targeting:Touch(actor, target)
        end
    end
end

function Magic:ReleaseSpell(actor, target, source)
    if source.Fizzle then
        return
    end

    if source.Type == Enum.SpellType.Power then
        if not self:UsePower(actor, source.SpellId) then
            return
        end
    else
        local combat = self.Combat
        local spell = Records.Spells:Get(source.SpellId)
        local school = source.Effects[1].School or 'Mysticism'
        local chance

        if spell and actor.Morrowind then
            local _, success, effectiveSchool = Rules.CastChance(Records, actor, spell, true)
            school = effectiveSchool
            chance = success
        elseif (actor:GetAttribute('Silence') or 0) > 0 then
            chance = 0
        else
            chance = 2 * combat:Stat(actor, school) + combat:Stat(actor, 'Willpower') / 5
                + combat:Stat(actor, 'Luck') / 10 - source.Cost - (actor:GetAttribute('Sound') or 0)
        end

        if not actor:GetAttribute('GodMode') and math.random(0, 99) >= chance then
            self:CastMessage(actor, '#{sMagicSkillFail}')
            combat.ActorService:PlaySound3D(actor, 'Spell Failure ' .. school)
            combat:Notify(actor, 'Failed')
            return
        end

        if not spell or not bit32.btest(spell.Flags, 4) then
            combat.Progression:Use(actor, school, 1)
        end
    end

    self:Launch(actor, target, source, 'Cast', nil, self:TouchTarget(actor, target, source))
end

function Magic:UseItem(actor, target, action, id)
    local source = if action == 'Enchantment' then self:SelectionSource(actor, action, id)
        else self.Native.Source(actor, action, id)

    if not source or #source.Effects == 0 then
        return false
    end

    local touched

    if source.Item then
        source.Name = source.Item.Name
    end

    if action == 'Enchantment' then
        touched = self:TouchTarget(actor, target, source)

        for _, effect in source.Effects do
            if effect.Range == 1 and not CanReceive(touched, effect) then
                return false
            end
        end

        source.SpellId = self.Native.RecordId(source.Item)
        local cost = math.clamp(source.Cost, 0, 1000000)
        local charge = if source.Type == 0 then 0 else self:ChargeCost(actor, source.Item, cost)

        if not self:SpendCharge(source.Item, charge, source.Type == 0) then
            return false
        end

        self:BreakInvisibility(actor)

        if source.Type == Enum.EnchantmentType.WhenUsed then
            self:AwardEnchant(actor, 2)
        end
    else
        source.SpellId = id:gsub('^record:', '')
    end

    self:Launch(actor, target, source, action, nil, touched)
    return true
end

return Magic
