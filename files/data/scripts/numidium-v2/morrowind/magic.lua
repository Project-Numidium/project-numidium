local Magic = {}
Magic.__index = Magic

local vitalEffects = {
    FireDamage = 'Health', FrostDamage = 'Health', ShockDamage = 'Health', Poison = 'Health',
    DamageHealth = 'Health', DamageFatigue = 'Fatigue', DamageMagicka = 'Magicka',
    RestoreHealth = 'Health', RestoreFatigue = 'Fatigue', RestoreMagicka = 'Magicka',
    AbsorbHealth = 'Health', AbsorbFatigue = 'Fatigue', AbsorbMagicka = 'Magicka',
}

function Magic.new(combat)
    local self = setmetatable({}, Magic)
    self.Combat = combat
    self.Native = combat.Native

    return self
end

function Magic:ApplyLock(caster, target, effect, magnitude)
    if target:GetAttribute('Organic') or target:GetAttribute('Scripted') then
        return
    end

    local level = target:GetAttribute('LockLevel') or 0

    if effect.Id == 'Open' and target:GetAttribute('Locked') then
        if caster and (target:GetAttribute('Owner') or '') ~= '' then
            self.Combat:Crime(caster, target, 'Unlock')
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
        self.Combat:Engage(caster, target)

        if not reflected and not effect.Unreflectable and math.random(100) <= (target:GetAttribute('Reflect') or 0) then
            self:Inflict(target, caster, effect, true)
            return
        end

        local resistance = target:GetAttribute(effect.Resistance or 'ResistMagicka') or 0
        local weakness = target:GetAttribute(effect.Weakness or 'WeaknessToMagicka') or 0

        effect.Power *= math.clamp(1 + (weakness - resistance) / 100, 0, 10)
    end

    if effect.Power <= 0 then
        return
    end

    if effect.Duration <= 0 and vitalEffects[effect.Id] then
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
    end

    if not target:GetAttribute('Dead') then
        self.Combat:Notify(target, 'Magic')
    end
end

function Magic:Remove(target, key, effect)
    if not vitalEffects[effect.Id] then
        self:Modify(target, effect, -1)
    end

    self.Native.Save(target, key, nil, true)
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

    if action == 'Cast' then
        if actor:GetAttribute('Magicka') < cost or (actor:GetAttribute('Silence') or 0) > 0 then
            return false
        end

        combat:Change(actor, 'Magicka', -cost, actor)
        local chance = 2 * combat:Stat(actor, school) + combat:Stat(actor, 'Willpower') / 5
            + combat:Stat(actor, 'Luck') / 10 - cost - (actor:GetAttribute('Sound') or 0)

        if math.random(100) > chance then
            combat:Notify(actor, 'Failed')
            return true
        end

        combat.Progression:Use(actor, school, 1)
    elseif action == 'Enchantment' then
        if source.Type ~= 2 and source.Type ~= 0 then
            return false
        end

        local charge = if source.Type == 0 then 0 else math.max(1, math.floor(cost))

        if not self.Native.Spend(source.Item, 0, charge, source.Type == 0) then
            return false
        end

        combat.Progression:Use(actor, 'Enchant', 1)
    end

    self:Launch(actor, touched or target, source, action)
    return true
end

return Magic
