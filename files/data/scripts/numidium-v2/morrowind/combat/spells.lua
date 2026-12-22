local Spells = {}
Spells.__index = Spells

local healing = {RestoreHealth = 'Health', RestoreFatigue = 'Fatigue', RestoreMagicka = 'Magicka'}
local attributePriority = {
    Strength = 1, Intelligence = 0.5, Willpower = 0.6, Agility = 0.7,
    Speed = 0.5, Endurance = 0.8, Personality = 0.7, Luck = 0.3,
}
local boundSkills = {
    BoundDagger = 'ShortBlade', BoundMace = 'BluntWeapon', BoundLongsword = 'LongBlade',
    BoundBattleAxe = 'Axe', BoundSpear = 'Spear', BoundLongbow = 'Marksman',
}
local combatEffects = {
    FireDamage = true, FrostDamage = true, ShockDamage = true, Poison = true,
    Blind = true, Sound = true, Silence = true, Paralyze = true, Sanctuary = true,
    Shield = true, Chameleon = true, Reflect = true, SpellAbsorption = true,
    Burden = true, Feather = true, DisintegrateArmor = true, DisintegrateWeapon = true,
}

function Spells.new(combat)
    local self = setmetatable({}, Spells)
    self.Combat = combat
    self.Native = combat.Native
    self.Settings = combat.Settings
    self.Records = combat.Magic.Records
    self.Rules = combat.Magic.Rules

    return self
end

function Spells.Active(saved, caster)
    local active = {Sources = {}, Counts = {}, Balance = 0}

    for key, effect in saved do
        if not key:match('^Effect') then
            continue
        end

        if effect.SpellId and effect.Caster == caster then
            active.Sources[effect.SpellId] = true
        end

        if effect.Summon then
            active.Summoned = true
        end

        if effect.BoundSlot == 'CarriedRight' then
            active.BoundWeapon = true
        end

        active.Counts[effect.Id] = (active.Counts[effect.Id] or 0) + 1
        active.Balance += if effect.Harmful then 1 else -1
    end

    return active
end

function Spells.RestorePriority(actor, stat, amount)
    local maximum = actor:GetAttribute('Max' .. stat) or 0
    local current = actor:GetAttribute(stat) or 0
    local damage = maximum - current
    local priority = if stat == 'Health' then 4 else 2

    if damage <= 0 or maximum <= 0 then
        return 0
    end

    if stat == 'Magicka' and not (actor.Record and actor.Record.Spells and actor.Record.Spells[1]) then
        return 0
    end

    local excess = if current > maximum / 2 then math.max(0, amount - damage) else 0
    return (priority - 1) / 2 * (damage / maximum + 0.6) ^ (priority * 2)
        + priority * (amount - 3 * excess) / maximum - 0.5
end

function Spells:Priority(context, effect, amount)
    local actor, target = context.Actor, context.Target
    local id = effect.Id
    local active = context.Self
    local stance = target:GetAttribute('Stance')
    local disabled = target:GetAttribute('KnockedDown') or (target:GetAttribute('Paralyze') or 0) > 0

    if healing[id] then
        return Spells.RestorePriority(actor, healing[id], amount)
    elseif id == 'Dispel' then
        return if effect.Range == 0 then math.max(0, active.Balance) / 5 else math.min(0, context.Enemy.Balance) / 5
    elseif id:match('^Summon') then
        return if not active.Summoned and self.Combat.AI.Effects:SummonRecord(id) then 3 else 0
    elseif id:match('^Bound') then
        if not actor.Inventory or active.Counts[id] or not self.Combat.AI.Effects:BoundRecord(id) then
            return 0
        end

        local skill = boundSkills[id]

        if skill then
            if active.BoundWeapon or not self.Combat.AI.Weapons.CanWield(actor)
                or (id == 'BoundLongbow' and not context.Ammo[12]) then
                return 0
            end

            return 2 * (50 + self.Combat:Stat(actor, skill)) / 100
        end

        return if actor:IsA('NPC') then 1 else 0
    elseif id == 'Blind' then
        return if stance == 'Weapon' and not disabled then 1 else 0
    elseif id == 'Sound' or id == 'Silence' then
        return if stance == 'Spell' and not disabled and (target:GetAttribute('Silence') or 0) <= 0 then 1 else 0
    elseif id == 'Chameleon' then
        return self.Settings.fcombatinvisomult or 0.2
    elseif id == 'DisintegrateWeapon' or id == 'DisintegrateArmor' then
        return if self.Combat.AI.Effects:FindEquipment(target, id) then 1 else 0
    elseif id == 'Feather' or id == 'Burden' then
        local subject = if id == 'Feather' then actor else target
        local excess = (subject:GetAttribute('Burden') or 0) - (subject:GetAttribute('Feather') or 0)

        if (id == 'Feather') ~= (excess > 0) then
            return 0
        end

        return if amount >= math.abs(excess) then 3 else 1
    elseif id:match('Disease') or id:match('^Resist') then
        return 0
    elseif combatEffects[id] or id:match('^Fortify') or id:match('^Drain') or id:match('^Absorb')
        or id:match('^Damage') or id:match('^Weakness') then
        if effect.Stat ~= '' and effect.Harmful and self.Combat:Stat(target, effect.Stat) <= 0 then
            return 0
        end

        if effect.Harmful and attributePriority[effect.Stat] then
            return attributePriority[effect.Stat]
        end

        return 1
    end

    return 0
end

function Spells:RateEffect(context, effect, strike)
    local actor, target = context.Actor, context.Target
    local id = effect.Id
    local data = self.Records.MagicEffects:Get(id)
    local flags = if data then data.Flags or 0 else 0
    local ranged = effect.Range == 2
    local harmful = effect.Harmful == true
    local own = effect.Range == 0
    local subject = if own then actor else target

    if ranged and context.Underwater then
        return 0
    elseif id == 'CurePoison' or id == 'CureParalyzation' then
        local cure = if id == 'CurePoison' then 'Poison' else 'Paralyze'
        return if own then 1001 * (context.Self.Counts[cure] or 0) else 0
    elseif bit32.btest(flags, 8) and (subject:GetAttribute(id) or 0) > 0 then
        return 0
    end

    local duration = if bit32.btest(flags, 4) then 1 else math.max(1, effect.Duration)
    local magnitude = if bit32.btest(flags, 8) then 1 else math.max(1, (effect.Min + effect.Max) / 2)
    local amount = magnitude * duration
    local priority = self:Priority(context, effect, amount)

    if harmful and not own then
        priority *= self.Combat.Magic.ResistanceMultiplier(target, effect)
    end

    local cost = (if data then data.BaseCost or 1 else 1) * (0.1 * amount + 0.05 * effect.Area)
        * (self.Settings.feffectcostmult or 1)
    local multiplier = if ranged then self.Settings.fairangemagicspellmult else self.Settings.faimagicspellmult
    local rating = priority * cost * (if strike then 1 else multiplier or 1)

    return if harmful == own then -rating else rating
end

function Spells:Rate(context, source, id, strike)
    local score = 0
    local range = 'self'

    for _, effect in source.Effects do
        local active = if effect.Range == 0 then context.Self else context.Enemy

        if id and active.Sources[id] then
            return 0
        end

        if effect.Range == 1 then
            range = 'touch'
        elseif effect.Range == 2 and range ~= 'touch' then
            range = 'target'
        end

        score += self:RateEffect(context, effect, strike)
    end

    return score, range
end

function Spells:CanPay(actor, item)
    local enchantment = item.Record and item.Record.Enchantment

    if not enchantment then
        return false
    end

    local charge = self.Rules.ItemCharge(self.Records, enchantment, item.Charge)
    return charge >= self.Combat.Magic:ChargeCost(actor, item)
end

function Spells:StrikeRating(context, item, expendable)
    local source = self.Native.Source(context.Actor, 'Enchantment', item.Id)

    if source and source.Type == 1 and (expendable or self:CanPay(context.Actor, item)) then
        return self:Rate(context, source, nil, true)
    end

    return 0
end

function Spells:ChooseItem(context, best)
    local actor = context.Actor

    for _, item in context.Items do
        if item.Script ~= '' then
            continue
        end

        local potion = item:IsA('Potion')
        local action = if potion then 'Consume' else 'Enchantment'
        local id = if potion then 'record:' .. self.Native.RecordId(item) else item.Id
        local source = self.Native.Source(actor, action, id)

        if not source or (not potion and source.Type ~= 0 and (source.Type ~= 2 or not self:CanPay(actor, item))) then
            continue
        end

        if not potion and source.Type == 2 and actor:IsA('NPC') and not item.EquippedSlot then
            continue
        end

        local score, range = self:Rate(context, source, self.Native.RecordId(item))

        if not potion and source.Type == 2 then
            score *= 1.25
        end

        if score > best.Score then
            best = {Kind = action, Source = id, Item = item, Score = score, Range = range, Confidence = math.huge}
        end
    end

    return best
end

function Spells:ChooseSpell(context, best)
    local actor = context.Actor

    if actor:GetAttribute('PlayerMagicDisabled') or not actor.Record or not actor.Morrowind then
        return best
    end

    local inherited = self.Rules.Inherited(self.Records, actor)

    for _, id in actor.Record.Spells or {} do
        local spell = self.Records.Spells:Get(id)

        if not spell or spell.Type ~= self.Native.Enum.SpellType.Spell or inherited[string.lower(id)] then
            continue
        end

        local _, chance = self.Rules.CastChance(self.Records, actor, spell)
        local source = if chance > 0 then self.Native.Source(actor, 'Cast', spell.RecordId) else nil

        if not source then
            continue
        end

        local score, range = self:Rate(context, source, spell.RecordId)
        score *= chance / 100

        if score > best.Score then
            local multiplier = if range == 'target' then self.Settings.fairangemagicspellmult else self.Settings.faimagicspellmult
            best = {
                Kind = 'Cast',
                Source = spell.RecordId,
                Score = score,
                Range = range,
                Confidence = chance * (multiplier or 1),
            }
        end
    end

    return best
end

return Spells
