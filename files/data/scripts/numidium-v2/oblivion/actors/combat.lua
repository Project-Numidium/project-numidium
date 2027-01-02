local Combat = {}
Combat.__index = Combat

function Combat.new(actor)
    return setmetatable({Actor = actor}, Combat)
end

function Combat:Stop()
    local actor = self.Actor
    local fighting = actor.Object.Combat.IsInCombat
    ObjectFields.Write(actor.Object, ObjectFields.Combat.IsInCombat, nil)
    ObjectFields.Write(actor.Object, ObjectFields.Combat.TargetFormId, nil)
    if fighting and actor.Form ~= 0x14 then
        ObjectFields.Write(actor.Object, ObjectFields.Movement.Stance, nil)
        ObjectFields.Write(actor.Object, ObjectFields.Movement.IsRunning, false)
    end
    actor.AI:Evaluate()
    self.Impact = nil
    self.Cooldown = nil
    self.Victim = nil
end

function Combat:Ready()
    local actor = self.Actor
    if actor.Form ~= 0x14 then
        ObjectFields.Write(actor.Object, ObjectFields.Movement.Stance, 'Weapon')
        ObjectFields.Write(actor.Object, ObjectFields.Movement.IsRunning, true)
    end
end

-- Enter combat on one side only. OnStartCombat may stop or redirect it.
local function Engage(self, target)
    local actor = self.Actor
    local object = actor.Object
    if not object or not object.IsValid or object.IsDisabled or not target or not target.Object
        or not target.Object.IsValid or target.Object.IsDisabled or target.Object == object
        or actor.Life:IsDead() or target.Life:IsDead() or object.Parent ~= target.Object.Parent
        or (actor.Object.Combat.TargetFormId == target.Form and self.Victim == target.Object) then
        return false
    end

    ObjectFields.Write(object, ObjectFields.Combat.IsInCombat, true)
    ObjectFields.Write(object, ObjectFields.Combat.TargetFormId, target.Form)
    self:Ready()
    self.Impact = nil
    self.Cooldown = 0.45
    self.Victim = target.Object
    local bridge = actor.World.Bridge
    bridge:Emit(actor, 'OnStartCombat', bridge:Filter(target))
    return self.Victim == target.Object
end

function Combat:Start(target)
    if not Engage(self, target) or target.Form == 0x14 then
        return
    end

    -- A new attacker must not displace an existing opponent or reset a swing.
    local defender = target.Object
    if defender.IsValid and not defender.Combat.IsInCombat and not defender.AI.IsUnconscious
        and not defender.Life.IsKnockedDown then
        Engage(target.Combat, self.Actor)
    end
end

function Combat:Swing(weapon)
    local object = self.Actor.Object
    local sequence = (object.Combat.AttackSequence or 0) + 1
    self.SwingWeapon = weapon and weapon.RecordId
    self.Impact = ActorAnimation.ImpactTime(self.Actor.World.Services.AnimationService, self.Actor.Record,
        weapon and weapon.WeaponType, sequence)
    self.Cooldown = math.max(self.Impact, 1 / math.max(0.1, weapon and weapon.AttackSpeed or 1))
    ObjectFields.Write(object, ObjectFields.Combat.AttackSequence, sequence)
end

function Combat:TickSwing(delta)
    self.Cooldown = math.max(0, (self.Cooldown or 0) - delta)
    if self.Impact == nil then
        return false
    end
    self.Impact -= delta
    if self.Impact > 0 then
        return false
    end
    self.Impact = nil
    local equipment = self.Actor.Object.Equipment
    local weapon = equipment and equipment:GetRecord('CarriedRight')
    return self.SwingWeapon == (weapon and weapon.RecordId)
end

function Combat:Strike(target, weapon)
    if target.Object.Life.IsGhost then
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
    elseif target.Form ~= 0x14 and not target.Object.Combat.IsInCombat then
        Engage(target.Combat, actor)
    end
end

-- An attack request carries no target or damage. Choose the nearest visible
-- opponent in the server pose's forward arc, using the same strike as NPCs.
function Combat:Attack()
    local actor = self.Actor
    local object = actor.Object
    if object.Movement.Stance ~= 'Weapon' or object.Movement.IsBlocking
        or actor.Life:IsDead() or object.Life.IsKnockedDown or (self.Cooldown or 0) > 0 then
        return
    end
    local weapon = object.Equipment and object.Equipment:GetRecord('CarriedRight')
    self:Swing(weapon)
end

function Combat:UpdatePlayer(delta)
    local impact = self:TickSwing(delta)
    if self.Cooldown == 0 then
        self.Cooldown = nil
    end
    if not impact then
        return
    end
    local actor = self.Actor
    local object = actor.Object
    if actor.Life:IsDead() or object.Life.IsKnockedDown or object.Movement.Stance ~= 'Weapon' then
        return
    end
    local weapon = object.Equipment and object.Equipment:GetRecord('CarriedRight')
    local reach = 96 * math.max(0.6, weapon and weapon.Reach or 1)
    local yaw = object.Rotation:ToEulerAngles().Z
    local height = actor.World.Vector.new(0, 0, 48)
    local target
    for _, other in actor.World.Active do
        local candidate = other.Object
        if not candidate.IsValid or candidate.Parent ~= object.Parent or candidate.IsDisabled
            or candidate == object or other.Life:IsDead() or candidate.Life.IsGhost then
            continue
        end
        local delta = candidate.Position - object.Position
        local distance = delta.Magnitude
        if distance <= reach and delta.X * math.sin(yaw) + delta.Y * math.cos(yaw) >= distance * 0.5
            and not object.Parent.Physics:Raycast(object.Position + height, candidate.Position + height) then
            target = other
            reach = distance
        end
    end
    if target then
        self:Strike(target, weapon)
    end
end

function Combat:Update(delta)
    local actor = self.Actor
    local object = actor.Object
    local form = actor.Object.Combat.TargetFormId
    if not form or actor.Object.AI.IsUnconscious then
        return
    end

    -- A player FormID is shared. Keep the actual victim across listener changes.
    local target = if form == 0x14 and self.Victim and self.Victim.IsValid
        then actor.World:Player(self.Victim) else actor.World:Resolve(form)
    if not target or not target.Object or (self.Victim and self.Victim ~= target.Object)
        or target.Object.Parent ~= object.Parent or target.Life:IsDead()
        or target.Object.IsDisabled or target.Object.Life.IsKnockedDown then
        self:Stop()
        return
    end
    local weapon = object.Equipment and object.Equipment:GetRecord('CarriedRight')
    local reach = 96 * math.max(0.6, weapon and weapon.Reach or 1)
    local impact = self:TickSwing(delta)
    if actor.Movement:Walk(target.Id, delta, target.Object.Position, reach, true) then
        actor.Movement:Turn(target.Object.Position, delta, 180)
        if impact or self.Cooldown <= 0 then
            local height = actor.World.Vector.new(0, 0, 64)
            local hit = object.Parent.Physics:Raycast(object.Position + height, target.Object.Position + height)
            if hit then
                return
            end
            if impact then
                self:Strike(target, weapon)
            else
                self:Swing(weapon)
            end
        end
    end
end

return table.freeze(Combat)
