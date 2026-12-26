local Weapons = {}
Weapons.__index = Weapons

function Weapons.new(combat)
    return setmetatable({Combat = combat, Native = combat.Native, Settings = combat.Settings}, Weapons)
end

function Weapons.CanWield(actor)
    return not actor:IsA('Creature') or (actor.Record and bit32.btest(actor.Record.Flags or 0, 4))
end

function Weapons.MeanDamage(data)
    local chop = (data.Min + data.Max) / 2

    if data.Type >= 9 then
        return if data.Type == 11 then chop * 2 else chop
    end

    local slash = ((data.SlashMin or 0) + (data.SlashMax or 0)) / 2
    local thrust = ((data.ThrustMin or 0) + (data.ThrustMax or 0)) / 2
    local total = chop + slash + thrust

    return if total > 0 then (chop ^ 2 + slash ^ 2 + thrust ^ 2) / total else 0
end

function Weapons:Skill(actor, kind)
    local name = self.Combat.WeaponSkills[kind] or 'Marksman'
    return self.Combat:Skill(actor, name)
end

function Weapons:Rate(context, item, data, ammo)
    local actor, target = context.Actor, context.Target
    local kind = data.Type
    local skill = math.floor(self:Skill(actor, kind))
    local launcher = kind == 9 or kind == 10
    local wears = kind < 11 and data.Condition > 0

    if skill <= 0 or (launcher and not ammo) or (wears and item.Condition <= 0)
        or (kind >= 9 and context.Underwater) then
        return 0
    end

    -- Creature skill specialization controls eligibility, but Combat controls accuracy.
    if actor:IsA('Creature') then
        skill = self.Native.Stats(actor).Combat or 0
    end

    local condition = if wears then item.Condition / data.Condition else 1
    local strength = (self.Settings.fdamagestrengthbase or 0.5)
        + self.Combat:Stat(actor, 'Strength') * (self.Settings.fdamagestrengthmult or 0.1) * 0.1
    local rating = Weapons.MeanDamage(data) * condition * strength

    if launcher then
        rating += ammo.Score
    elseif self.Combat.IsNormalWeapon(item) then
        local resistance = (target:GetAttribute('ResistNormalWeapons') or 0)
            - (target:GetAttribute('WeaknessToNormalWeapons') or 0)
        rating *= math.max(0, 1 - resistance / 100)
    elseif target:GetAttribute('Werewolf') and self.Combat.IsSilver(item) then
        rating *= self.Settings.fwerewolfsilverweapondamagemult or 2
    end

    rating += self.Combat.AI.Spells:StrikeRating(context, item, kind >= 11)

    local accuracy = (skill + self.Combat:AgilityBonus(actor)) * self.Combat.FatigueTerm(actor)
        + (actor:GetAttribute('FortifyAttack') or 0) - (actor:GetAttribute('Blind') or 0)
    local defense = if target:GetAttribute('Fatigue') < 0 then 0 else self.Combat:Avoidance(target, false)
    local chance = math.clamp(math.round(accuracy - defense) / 100, 0.01, 1)
    local speed = if kind >= 12 then 1 else data.Speed or 1
    local multiplier = self.Settings.faimeleeweaponmult or 2

    if kind >= 9 and context.OutsideReach then
        multiplier = self.Settings.fairangemeleeweaponmult or 5
    end

    return rating * chance * speed * multiplier
end

function Weapons:FindAmmo(context)
    local best = {}

    for _, item in context.Items do
        if item:IsA('Weapon') then
            local data = self.Native.Stats(item)
            local kind = data.Type

            if kind == 12 or kind == 13 then
                local score = self:Rate(context, item, data)

                if score > 0 and (not best[kind] or score > best[kind].Score) then
                    best[kind] = {Item = item, Data = data, Score = score}
                end
            end
        end
    end

    return best
end

-- Flee checks use the vanilla maximum damage formula independently of expected DPS.
function Weapons:Confidence(context, data, ammo)
    local actor = context.Actor
    local melee = self.Settings.faimeleeweaponmult or 2
    local chop = data.Max * melee

    if data.Type >= 9 then
        chop = if ammo and not context.Target.IsSwimming
            then (data.Max + ammo.Data.Max) * (self.Settings.fairangemeleeweaponmult or 5) else 0
    end

    local damage = math.max(chop, (data.SlashMax or 0) * melee, (data.ThrustMax or 0) * melee)
    return self.Combat:Armor(actor, true) * (self.Settings.faimeleearmormult or 1)
        + damage * self:Skill(actor, data.Type) / 100
end

function Weapons:Choose(context, best)
    if not Weapons.CanWield(context.Actor) then
        return best
    end

    for _, item in context.Items do
        if not item:IsA('Weapon') then
            continue
        end

        local data = self.Native.Stats(item)
        local kind = data.Type

        if not kind or kind >= 12 then
            continue
        end

        local ammo = if kind == 9 or kind == 10 then context.Ammo[kind + 3] else nil
        local score = self:Rate(context, item, data, ammo)

        if score > best.Score then
            best = {
                Kind = 'Weapon',
                Item = item,
                Ammo = ammo and ammo.Item,
                Data = data,
                Score = score,
                Confidence = self:Confidence(context, data, ammo),
                Ranged = self.Combat.IsRangedWeapon(kind),
            }
        end
    end

    return best
end

function Weapons:SetSlot(actor, slot, item)
    local inventory = self.Native.Inventory
    local previous = actor.Equipment:GetItem(slot)

    if previous == item then
        return true
    elseif previous and not inventory:Execute(actor, 'Unequip', previous, nil, nil, slot) then
        return false
    end

    if not item or inventory:Execute(actor, 'Equip', item, nil, nil, slot) then
        return true
    end

    if previous then
        inventory:Execute(actor, 'Equip', previous, nil, nil, slot)
    end

    return false
end

function Weapons:Equip(actor, action)
    if action.Ammo and not self:SetSlot(actor, 'Ammunition', action.Ammo) then
        return false
    end

    return self:SetSlot(actor, 'CarriedRight', action.Item)
end

return Weapons
