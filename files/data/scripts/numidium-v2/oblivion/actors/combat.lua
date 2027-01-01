local Combat = {}
Combat.__index = Combat

function Combat.new(actor)
    return setmetatable({Actor = actor}, Combat)
end

function Combat:Stop()
    local actor = self.Actor
    actor.Object:SetAttribute('InCombat', nil, true)
    actor.Object:SetAttribute('CombatTarget', nil, true)
    actor.AI:Evaluate()
    self.Cooldown = nil
    self.Victim = nil
end

function Combat:Start(target)
    local actor = self.Actor
    local object = actor.Object
    if not object or not target or not target.Object or target.Object == object
        or actor.Life:IsDead() or target.Life:IsDead() or object.Parent ~= target.Object.Parent
        or (actor:Get('CombatTarget') == target.Form and self.Victim == target.Object) then
        return
    end
    object:SetAttribute('InCombat', true, true)
    object:SetAttribute('CombatTarget', target.Form, true)
    self.Cooldown = 0.45
    self.Victim = target.Object
    local bridge = actor.World.Bridge
    bridge:Emit(actor, 'OnStartCombat', bridge:Filter(target))
end

function Combat:Strike(target, weapon)
    if target:Get('Ghost') then
        return
    end
    local actor = self.Actor
    local bridge = actor.World.Bridge
    target.Life:Damage(math.max(1, weapon and weapon.BaseDamage or 1))
    bridge:Emit(target, 'OnHit', bridge:Filter(actor))
    if target.Life:IsDead() then
        return
    end
    if target.Life:Health() <= 0 then
        target.Life:Kill(actor)
    elseif target.Form ~= 0x14 and not target:Get('InCombat') then
        target.Combat:Start(actor)
    end
end

function Combat:Update(delta)
    local actor = self.Actor
    local object = actor.Object
    local form = actor:Get('CombatTarget')
    if not form or actor:Get('Unconscious') then
        return
    end

    -- A player FormID is shared. Keep the actual victim across listener changes.
    local target = if form == 0x14 and self.Victim and self.Victim.IsValid
        then actor.World:Player(self.Victim) else actor.World:Resolve(form)
    if not target or not target.Object or (self.Victim and self.Victim ~= target.Object)
        or target.Object.Parent ~= object.Parent or target.Life:IsDead()
        or target:Get('Disabled') or target:Get('KnockedDown') then
        self:Stop()
        return
    end
    local weapon = object.Equipment and object.Equipment:GetRecord('CarriedRight')
    local reach = 96 * math.max(0.6, weapon and weapon.Reach or 1)
    self.Cooldown = math.max(0, (self.Cooldown or 0) - delta)
    if actor.Movement:Walk(target.Id, delta, target.Object.Position, reach, true) then
        actor.Movement:Turn(target.Object.Position, delta, 180)
        if self.Cooldown <= 0 then
            local height = actor.World.Vector.new(0, 0, 64)
            local hit = object.Parent.Physics:Raycast(object.Position + height, target.Object.Position + height)
            if hit then
                return
            end
            self.Cooldown = 1 / math.max(0.1, weapon and weapon.AttackSpeed or 1)
            self:Strike(target, weapon)
        end
    end
end

return table.freeze(Combat)
