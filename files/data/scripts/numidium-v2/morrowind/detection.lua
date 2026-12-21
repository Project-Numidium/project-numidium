local Detection = {}
Detection.__index = Detection

local awarenessInterval = 5

function Detection.new(combat, settings)
    local self = setmetatable({}, Detection)
    self.Combat = combat
    self.Settings = settings
    self.Time = 0
    self.Rolls = setmetatable({}, {__mode = 'k'})
    self.Sneakers = setmetatable({}, {__mode = 'k'})

    return self
end

-- Only the die roll is stable. Moving behind an observer changes the odds immediately.
function Detection:GetRoll(observer, actor)
    local rolls = self.Rolls[observer]

    if not rolls then
        rolls = setmetatable({}, {__mode = 'k'})
        self.Rolls[observer] = rolls
    end

    local roll = rolls[actor]

    if not roll or self.Time >= roll.Expires then
        roll = {Value = math.random(0, 99), Expires = self.Time + awarenessInterval}
        rolls[actor] = roll
    end

    return roll.Value
end

function Detection:SharesSpace(observer, actor)
    if not observer.Parent or not actor.Parent then
        return false
    end

    if observer.Parent ~= actor.Parent and not (observer.Parent:GetAttribute('GridX') and actor.Parent:GetAttribute('GridX')) then
        return false
    end

    return self.Combat.Native.CanInteract(actor, observer)
end

function Detection:CanObserve(observer, actor)
    if observer.ClassName == 'Actor' or observer:GetAttribute('Dead') or observer:GetAttribute('Disabled')
        or observer:GetAttribute('Companion') then
        return false
    end

    if observer:GetAttribute('Package') == 'Follow' and observer:GetAttribute('Target') == self.Combat.Native.Identity(actor) then
        return false
    end

    return self:SharesSpace(observer, actor)
end

function Detection.IsSneaking(actor)
    if not actor:GetAttribute('Sneaking') or actor:GetAttribute('Dead') or (actor:GetAttribute('Levitate') or 0) > 0 then
        return false
    end

    return not actor.IsSwimming
end

function Detection:Fatigue(actor)
    local maximum = actor:GetAttribute('MaxFatigue') or 0
    local fatigue = actor:GetAttribute('Fatigue') or maximum
    local ratio = if maximum < 1 then 1 else math.max(0, fatigue / maximum)

    return (self.Settings.ffatiguebase or 1.25) - (self.Settings.ffatiguemult or 0.5) * (1 - ratio)
end

function Detection:Skill(actor, multiplier)
    local stats = actor.Morrowind and actor.Morrowind.Stats
    local sneak = stats and stats.Skills.Sneak
    local agility = stats and stats.Attributes.Agility
    local luck = stats and stats.Attributes.Luck

    -- Creatures use their Stealth specialization in place of an individual skill.
    return (if sneak then sneak.Modified else self.Combat:Stat(actor, 'Sneak')) * multiplier
        + (if agility then agility.Modified else self.Combat:Stat(actor, 'Agility')) * 0.2
        + (if luck then luck.Modified else self.Combat:Stat(actor, 'Luck')) * 0.1
end

function Detection:Concealment(actor, distance)
    local settings = self.Settings
    local concealment = actor:GetAttribute('Chameleon') or 0

    if (actor:GetAttribute('Invisibility') or 0) > 0 then
        concealment += 100
    end

    if Detection.IsSneaking(actor) then
        local boots = actor.Equipment and actor.Equipment:GetItem('Boots')
        local weight = if boots and self.Combat.Native.Stats(actor).Grounded then boots.Weight else 0
        local skill = self:Skill(actor, settings.fsneakskillmult or 1) + weight * (settings.fsneakbootmult or -1)
        local range = (settings.fsneakdistancebase or 0.5) + distance * (settings.fsneakdistancemultiplier or 0.002)

        concealment += skill * range * self:Fatigue(actor)
    end

    return concealment
end

function Detection:IsAware(observer, actor, distance, freshRoll)
    if observer:GetAttribute('Dead') or observer:GetAttribute('Disabled') then
        return false
    end

    local settings = self.Settings
    local transform = observer.Transform
    local forward = transform.ForwardVector
    local offset = actor.Position - transform.Position
    local behind = offset.X * forward.X + offset.Y * forward.Y < 0
    local facing = if behind then settings.fsneaknoviewmult or 0.5 else settings.fsneakviewmult or 1.5
    local perception = self:Skill(observer, 1) - (observer:GetAttribute('Blind') or 0)
    local threshold = self:Concealment(actor, distance) - perception * self:Fatigue(observer) * facing
    local roll = if freshRoll then math.random(0, 99) else self:GetRoll(observer, actor)

    return roll >= threshold
end

function Detection:CanSee(observer, actor, distance)
    return self.Combat.HasLineOfSight(observer, actor) and self:IsAware(observer, actor, distance)
end

function Detection.IsMagicallyHidden(actor)
    return (actor:GetAttribute('Invisibility') or 0) > 0 or (actor:GetAttribute('Chameleon') or 0) >= 75
end

-- Already engaged opponents can lose a magically hidden target even during pursuit.
function Detection:LostTarget(observer, actor)
    return Detection.IsMagicallyHidden(actor) and not self:IsAware(observer, actor, self.Combat.Distance(observer, actor), true)
end

function Detection:CheckObservers(actor)
    local radius = self.Settings.fsneakusedist or 500
    local observed = false

    for _, observer in self.Combat.Actors do
        local distance = self.Combat.Distance(observer, actor)

        if distance <= radius and self:CanObserve(observer, actor) and self.Combat.HasLineOfSight(observer, actor) then
            if self:IsAware(observer, actor, distance) then
                return true, false
            end

            observed = true
        end
    end

    return false, observed
end

function Detection:UpdatePlayer(actor, delta)
    local state = self.Sneakers[actor]
    local owner = self.Combat.Native.ReplicationScope.Owner

    if not Detection.IsSneaking(actor) then
        if state or actor:GetAttribute('SneakUndetected') ~= nil then
            self.Sneakers[actor] = nil
            actor:SetAttribute('SneakUndetected', nil, owner)
        end

        return
    end

    if not state then
        state = {SkillTime = 0, NextIndicator = 0}
        self.Sneakers[actor] = state
    end

    local delay = math.max(0, self.Settings.fsneakusedelay or 1)
    local detected, avoidedNotice = self:CheckObservers(actor)

    -- Time accumulates in an empty room, but skill use requires a real observer.
    state.SkillTime = if detected then 0 else state.SkillTime + delta

    if avoidedNotice and state.SkillTime > delay then
        state.SkillTime -= delay
        local skill = actor.Morrowind and actor.Morrowind.Stats.Skills.Sneak

        if skill then
            skill:Use()
        end
    end

    if self.Time >= state.NextIndicator then
        state.NextIndicator = self.Time + delay

        if actor:GetAttribute('SneakUndetected') ~= (not detected) then
            actor:SetAttribute('SneakUndetected', not detected, owner)
        end
    end
end

function Detection:Update(delta)
    if delta <= 0 then
        return
    end

    self.Time += delta

    for _, actor in self.Combat.Players do
        self:UpdatePlayer(actor, delta)
    end
end

return Detection
