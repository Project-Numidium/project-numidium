local Recharge = ...

local Recovery = {}
Recovery.__index = Recovery

function Recovery.new(combat)
    local self = setmetatable({}, Recovery)
    self.Combat = combat
    self.Native = combat.Native
    self.Settings = combat.Native.Settings

    return self
end

function Recovery:StuntedHours(actor)
    if self.Combat.Magic:HasStuntedMagicka(actor) then
        return math.huge
    end

    local remaining = 0

    local character = actor.Morrowind

    for _, effect in (character and character.ActiveEffects) or {} do
        if effect.Id == 'StuntedMagicka' then
            if effect.Remaining < 0 then
                return math.huge
            end

            remaining = math.max(remaining, effect.Remaining)
        end
    end

    local scale = self.Native.TimeService:GetTime().TimeScale
    return remaining * (if scale == 0 then 1 else scale) / 3600
end

function Recovery:Rates(actor)
    local health = self.Combat:Stat(actor, 'Endurance') * 0.1
    local magicka = self.Combat:Stat(actor, 'Intelligence') * (self.Settings.frestmagicmult or 0.15)

    return health, magicka
end

local function Missing(actor, stat)
    return math.max(0, actor:GetAttribute('Max' .. stat) - actor:GetAttribute(stat))
end

function Recovery:UntilHealed(actor)
    local health, magicka = self:Rates(actor)
    local healing = if health > 0 then Missing(actor, 'Health') / health else 0
    local magic = if magicka > 0 then Missing(actor, 'Magicka') / magicka else 0
    local delay = self:StuntedHours(actor)

    if delay == math.huge then
        magic = 0
    elseif magic > 0 then
        magic += delay
    end

    return math.ceil(math.max(healing, magic))
end

function Recovery:Restore(actor, hours, sleeping)
    local combat = self.Combat
    local settings = self.Settings
    combat:Initialize(actor)

    if sleeping then
        local health, magicka = self:Rates(actor)
        local needsMagic = Missing(actor, 'Magicka') > 0
        local effectiveHours = if needsMagic then math.max(0, hours - self:StuntedHours(actor)) else 0

        if Missing(actor, 'Health') > 0 then
            combat:Change(actor, 'Health', health * hours)
        end

        if effectiveHours > 0 then
            combat:Change(actor, 'Magicka', magicka * effectiveHours)
        end
    end

    if Missing(actor, 'Fatigue') > 0 then
        local bag = actor.Inventory
        local weight = actor.Encumbrance or (bag and bag.TotalWeight) or 0
        local capacity = if bag then bag.Capacity else combat:Stat(actor, 'Strength') * 5
        local burden = math.clamp(weight / math.max(1, capacity), 0, 1)
        local rate = (settings.ffatiguereturnbase or 2.5) + (settings.ffatiguereturnmult or 0.02) * (1 - burden)

        rate *= (settings.fendfatiguemult or 0.1) * combat:Stat(actor, 'Endurance')
        combat:Change(actor, 'Fatigue', 3600 * hours * rate)
    end
end

function Recovery:Recharge(bag, duration)
    if bag and bag.IsResolved then
        local amount = (self.Settings.fmagicitemrechargepersecond or 0.05) * duration

        for _, item in bag:GetItems() do
            if item.Charge >= 0 then
                local maximum = self.Combat.Magic:MaximumCharge(item)

                if maximum then
                    Recharge(item, amount, maximum)
                end
            end
        end
    end
end

function Recovery:Advance(source, hours)
    local objects = self.Native.Active()
    local scale = self.Native.TimeService:GetTime().TimeScale
    local duration = hours * 3600 / (if scale == 0 then 1 else scale)

    for _, actor in objects do
        if actor:IsA('Actor') or actor:IsA('Container') then
            self:Recharge(actor.Inventory, duration)
        end

        if not actor:IsA('Actor') or actor:GetAttribute('Dead') or actor:GetAttribute('Disabled') then
            continue
        end

        self:Restore(actor, hours, source == 'Rest')

        -- Missiles in flight cannot be resolved against positions hours later.
        for key, effect in self.Native.Load(actor) do
            if key:match('^Pending') then
                self.Combat.Targeting:Finish(actor, key, effect)
                self.Native.Save(actor, key, nil, true)
            end
        end

        self.Combat:UpdateObject(actor, duration)
    end

    self.Native.FastForward(objects)
end

return Recovery
