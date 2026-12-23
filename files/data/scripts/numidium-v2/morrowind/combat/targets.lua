local Targets = {}
Targets.__index = Targets

function Targets.new(combat)
    local self = setmetatable({}, Targets)
    self.Combat = combat
    self.Native = combat.Native
    self.Threats = setmetatable({}, {__mode = 'k'})
    self.Provoked = setmetatable({}, {__mode = 'k'})

    return self
end

-- A hostile persuasion response can still be waiting for the player to click Goodbye.
function Targets:Provoke(actor, enemy)
    self.Provoked[actor] = enemy
end

function Targets:Remember(actor, enemy)
    if actor.ClassName == 'Actor' then
        return
    end

    local threats = self.Threats[actor] or setmetatable({}, {__mode = 'k'})
    threats[enemy] = true
    self.Threats[actor] = threats
end

function Targets:Remembers(actor, enemy)
    local threats = self.Threats[actor]
    return threats ~= nil and threats[enemy] == true
end

function Targets:Forget(actor, enemy)
    if not enemy or self.Provoked[actor] == enemy then
        self.Provoked[actor] = nil
    end

    local threats = self.Threats[actor]

    if threats and enemy then
        threats[enemy] = nil
    end

    if not enemy or (threats and not next(threats)) then
        self.Threats[actor] = nil
    end
end

function Targets:Valid(actor, enemy)
    return enemy and enemy.IsValid and enemy ~= actor and actor.Parent == enemy.Parent
        and not enemy:GetAttribute('Dead') and not enemy:GetAttribute('Disabled')
        and self.Native.CanInteract(actor, enemy) and self.Combat.Distance(actor, enemy) <= 2048
end

function Targets:Leader(actor)
    local package = actor:GetAttribute('Package')

    if package == 'Follow' or package == 'Escort' then
        return self.Combat.ById[actor:GetAttribute('Target')]
    end

    return nil
end

function Targets:Select(actor, current)
    local combat = self.Combat
    local provoker = self.Provoked[actor]

    if provoker then
        if actor:GetAttribute('ConversationTarget') == provoker.Id then
            return current
        end

        self.Provoked[actor] = nil

        if self:Valid(actor, provoker) then
            return provoker
        end
    end

    local leader = self:Leader(actor)
    local threats = self.Threats[actor]
    local aggressive = not leader and not actor:GetAttribute('Summoner') and not actor:GetAttribute('Scripted')
        and (actor:GetAttribute('Fight') or self.Native.Stats(actor).Fight or 0) >= 90

    if not aggressive and not current and not threats and not leader then
        return nil
    end

    local best, score = nil, -math.huge

    for _, enemy in combat.Actors do
        local attacker = combat.Engaged[enemy] == actor or (leader and combat.Engaged[enemy] == leader)
        local known = enemy == current or (threats and threats[enemy]) or attacker
        local assisting = leader and combat.Engaged[leader] == enemy

        if not known and not assisting and not (aggressive and enemy.ClassName == 'Actor') then
            continue
        end

        if not self:Valid(actor, enemy) or enemy == leader or self:Leader(enemy) == actor
            or (leader and self:Leader(enemy) == leader) then
            continue
        end

        local distance = combat.Distance(actor, enemy)
        local visible = combat.HasLineOfSight(actor, enemy)

        if not known and (distance > 768 or not visible or not combat.Detection:IsAware(actor, enemy, distance)) then
            continue
        end

        if combat.Detection:LostTarget(actor, enemy) then
            continue
        end

        -- Preserve a small preference for the current opponent so nearby players
        -- crossing paths don't make an actor oscillate between them every tick.
        local rating = (if visible then 1024 else 0) + (if attacker then 256 else 0)
            + (if enemy == current then 128 else 0) - distance

        if rating > score or (rating == score and best and enemy.Id < best.Id) then
            best = enemy
            score = rating
        end
    end

    return best
end

function Targets:Update(actor, think)
    local combat = self.Combat
    local current = combat.Engaged[actor]
    local target = if self:Valid(actor, current) then current else nil

    if actor.ClassName ~= 'Actor' and think and not combat.Crime.Pursuits[actor]
        and not combat.Attacks.Active[actor] then
        target = self:Select(actor, target)
    end

    if target and target ~= current then
        combat:Engage(actor, target)
    elseif not target and (current or actor:GetAttribute('InCombat')) then
        combat.Engaged[actor] = nil
        self.Native.StopMoving(actor)
        actor:SetAttribute('InCombat', false, true)
        actor:SetAttribute('CombatTarget', nil, true)
        -- Losing one opponent (including a disconnect) leaves the others eligible.
        combat.AI:Reset(actor, current)
    end

    return target
end

return Targets
