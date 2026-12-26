local Movement = {}
Movement.__index = Movement
local approachDistance = 64

function Movement.new(combat)
    local self = setmetatable({}, Movement)
    self.Combat = combat
    self.Native = combat.Native
    self.Settings = combat.Settings
    self.Vector3 = combat.Native.Vector3
    self.BaseReach = self.Settings.fcombatdistance or 128
    self.RangedReach = self.BaseReach * math.max(2, self.Settings.fhandtohandreach or 1) * 4
    self.ProjectileReach = self.Settings.fprojectilemaxspeed or self.RangedReach

    return self
end

function Movement.Underwater(actor, fraction)
    local level = actor.Parent:GetAttribute('WaterLevel')
    return level and actor.Position.Z + actor.CollisionHeight * fraction < level
end

function Movement.Distance(actor, target)
    local offset = target.Position - actor.Position
    return math.max(0, offset.Magnitude - actor.CollisionHalfDepth - target.CollisionHalfDepth)
end

function Movement:OpponentReach(target)
    if target:GetAttribute('Stance') == 'Weapon' then
        local weapon = target.Equipment:GetItem('CarriedRight')

        if weapon and weapon:IsA('Weapon') then
            local data = self.Native.Stats(weapon)

            if self.Combat.IsRangedWeapon(data.Type) then
                return self.ProjectileReach, true
            end

            return self.Combat:MeleeReach(target, data), false
        end
    end

    -- AI estimates an unarmed threat using hand-to-hand reach even for creatures.
    -- Actual creature contact still uses the full base combat distance.
    return self.BaseReach * (self.Settings.fhandtohandreach or 1), false
end

-- Weapon scoring and fleeing estimate potential range. Retreat instead considers
-- only the opponent's currently drawn weapon (OpponentReach).
function Movement:MaxAttackDistance(actor)
    local distance = 1
    local base = self.BaseReach

    if actor:IsA('NPC') and actor:GetAttribute('Werewolf') then
        base *= 1 + (self.Settings.fcombatdistancewerewolfmod or 0.3)
    end

    if actor:GetAttribute('Stance') == 'Spell' then
        distance = self.Combat.Magic:SelectedSpeed(actor) * math.max(1000, self.Settings.ftargetspellmaxspeed or 1000)
    else
        local weapon = actor.Equipment:GetItem('CarriedRight')

        if weapon and weapon:IsA('Weapon') then
            local data = self.Native.Stats(weapon)

            if self.Combat.IsRangedWeapon(data.Type) then
                local ammo = actor.Equipment:GetItem('Ammunition')
                distance = self.ProjectileReach * (if ammo then self.Native.Stats(ammo).Speed or 1 else 1)
            else
                distance = math.max(1, data.Reach or 1)
            end
        end
    end

    if distance <= 0 then
        distance = 1
    end

    return if distance < base then distance * base else distance
end

function Movement:Reach(actor, action)
    if action.Kind == 'Weapon' and action.Ranged then
        return self.ProjectileReach
    end

    if action.Kind == 'Consume' or action.Range == 'self' or action.Ranged then
        return self.RangedReach
    elseif action.Range == 'touch' then
        return self.BaseReach
    end

    return self.Combat:MeleeReach(actor, action.Data)
end

function Movement.Tolerance(action)
    if action.Range then
        return math.rad(5)
    end

    return math.rad(if action.Ranged then 0.5 else 3)
end

function Movement:ShouldFlee(context, action)
    local actor, enemy = context.Actor, context.Target
    local flee = actor:GetAttribute('Flee') or self.Native.Stats(actor).Flee or 0
    local settings = self.Settings
    local rating = flee

    if flee < 100 then
        local injury = 1 - actor:GetAttribute('Health') / math.max(1, actor:GetAttribute('MaxHealth'))
        rating = injury * (settings.faifleehealthmult or 0) + flee * (settings.faifleefleemult or 1)

        if actor:IsA('NPC') and enemy:GetAttribute('Werewolf')
            and (actor:GetAttribute('Level') or 1) < (settings.iwerewolfleveltoattack or 1) then
            rating = settings.iwerewolffleemod or 100
        end

        if rating ~= 0 then
            rating += (settings.ifightdistancebase or 0)
                - self.Combat.Distance(actor, enemy) * (settings.ffightdistancemultiplier or 0)
        end
    end

    return (rating >= 100 and rating > action.Confidence) or (action.Confidence == 0 and context.Self.Summoned)
end

function Movement.CanPursue(actor, target, reach)
    local flags = if actor:IsA('Creature') and actor.Record then actor.Record.Flags or 0 else 0
    local locomotion = bit32.band(flags, 0x70)

    if locomotion == 0x10 and not target.IsUnderwater then
        return false
    elseif (locomotion == 0x20 or locomotion == 0x40) and target.IsSwimming then
        return false
    elseif locomotion == 0x40 and (target:GetAttribute('WaterWalking') or 0) > 0 then
        return false
    end

    return actor.IsFlying or (target:GetAttribute('Levitate') or 0) <= 0 or target.Position.Z - actor.Position.Z <= reach
end

-- Backpedalling probes only scene geometry. A sidestep also avoids nearby actors.
function Movement:ClearStep(actor, direction, backwards)
    local depth = if backwards then actor.CollisionHalfDepth else actor.CollisionRadius
    local height = self.Vector3.new(0, 0, actor.CollisionHeight * 0.375)
    local origin = actor.Position + height
    local physics = actor.Parent.Physics
    local options = { Observer = actor, IgnoreActors = backwards, Exclude = if backwards then nil else { actor } }

    if not physics or physics:Raycast(origin, origin + direction * (depth + 16), options) then
        return false
    end

    local ahead = origin + direction * (depth + 96)
    return (not backwards and actor.IsFlying)
        or physics:Raycast(ahead, ahead - self.Vector3.new(0, 0, height.Z + 96), options) ~= nil
end

function Movement:Evade(actor, state, distance, delta, think, angle)
    if Movement.Underwater(actor, 0.5) then
        state.BackingUp = nil
        return false
    end

    if state.Action.Ranged then
        -- Reconsider on reaction ticks, but steer every frame through draw and release.
        if think or state.BackingUp == nil then
            local reach, ranged = self:OpponentReach(state.Target)
            state.BackingUp = not ranged and distance <= reach * 1.5
                and self:ClearStep(actor, actor.Transform.ForwardVector * -1, true)
        end

        if state.BackingUp then
            self.Native.Strafe(actor, 0, -1, delta)
        end

        return state.BackingUp
    elseif think and (actor:IsA('NPC') or self.Native.Stats(actor).Bipedal) then
        local flanked = angle > math.pi / 4

        if flanked or (distance <= self:OpponentReach(state.Target) and math.random() < 0.25) then
            local forward = actor.Transform.ForwardVector
            local side = if math.random() < 0.5 then 1 else -1
            local direction = self.Vector3.new(forward.Y, -forward.X, 0) * side

            if self:ClearStep(actor, direction, false) then
                state.Side = side
                state.Dodge = if flanked then 0.2 else 0.1 + math.random() * 0.1
            end
        end
    end

    if state.Dodge > 0 then
        state.Dodge -= delta
        self.Native.Strafe(actor, state.Side, 0, delta)
        return true
    end

    return false
end

function Movement:Pursue(actor, state, delta)
    local target = state.Target

    if not Movement.CanPursue(actor, target, state.Action.Reach) then
        self.Native.StopMoving(actor)
        return
    end

    if not state.Position or (actor.Position - state.Position).Magnitude > 24 then
        state.Position = actor.Position
        state.Stuck = 0
    end

    state.Stuck += delta

    if state.Stuck > 1.5 then
        -- Try the other side of a blocked approach without replacing the pathfinder.
        local offset = target.Position - actor.Position
        local side = self.Vector3.new(offset.Y, -offset.X, 0)

        if side.Magnitude > 0 then
            state.Flank = -(state.Flank or 1)
            state.Detour = target.Position + side.Unit * state.Flank * (target.CollisionRadius + 64)
            state.DetourTime = 0.75
        end

        state.Stuck = 0
    end

    if state.Detour and state.DetourTime > 0 then
        state.DetourTime -= delta
        self.Native.RunTo(actor, state.Detour, delta)
    else
        self.Native.RunTo(actor, target.Position, delta)
    end
end

function Movement:Flee(actor, state, distance, delta)
    local enemy = state.Target
    local away = actor.Position - enemy.Position
    local fleeDistance = self.Settings.ffleedistance or 1024

    if state.Escape and ((state.Escape - actor.Position).Magnitude < 48
        or (distance > fleeDistance and not self.Combat.HasLineOfSight(actor, enemy))) then
        state.Escape = nil
    end

    if not state.Escape then
        local trigger = self:MaxAttackDistance(enemy)

        if (trigger < 1000 and distance > trigger) or not self.Combat.HasLineOfSight(actor, enemy) then
            self.Native.StopMoving(actor)
            return
        end

        local point = self.Native.WanderPoint(actor, actor.Position, 1000000, math.random())

        if point and (point - actor.Position).Magnitude > 0 then
            state.Escape = point
            state.EscapeTime = 5
        else
            local direction = if away.Magnitude > 0 then away.Unit else actor.Transform.ForwardVector
            state.Escape = actor.Position + direction * fleeDistance
            state.EscapeTime = 1
        end
    end

    self.Native.RunTo(actor, state.Escape, delta)
    state.EscapeTime -= delta

    if state.EscapeTime <= 0 then
        state.Escape = nil
    end
end

function Movement:Update(actor, state, distance, delta, think)
    local target, action = state.Target, state.Action

    if not action.Ranged then
        state.BackingUp = nil
    else
        state.Dodge = 0
    end

    if action.Kind == 'Flee' then
        self:Flee(actor, state, distance, delta)
        return false
    end

    if action.Range == 'self' or action.Kind == 'Consume' then
        self.Native.StopMoving(actor)
        return true
    end

    local close = distance <= action.Reach

    if close and not action.Ranged then
        local trace = self.Combat.Targeting

        if action.Range == 'touch' then
            close = trace:Touch(actor, target) == target
        else
            close = trace:CanReach(actor, target, action.Reach)
        end
    elseif close then
        close = self.Combat.HasLineOfSight(actor, target)
    end

    if not close then
        state.ApproachComplete = false
        state.BackingUp = nil
        state.Dodge = 0
        self:Pursue(actor, state, delta)
        return false
    end

    state.Position = nil
    state.Detour = nil
    local angle = self.Native.FaceTarget(actor, target, delta) or math.pi

    -- Melee attacks may start at full reach. Finish closing to the original
    -- distance between bounds once per approach, then leave room to dodge.
    local melee = action.Kind == 'Weapon' and not action.Ranged
    local facing = angle <= Movement.Tolerance(action)

    if melee and distance <= approachDistance then
        state.ApproachComplete = true
    end

    local approach = (melee and not state.ApproachComplete) or (state.CastFollowUp and not action.Ranged)

    if approach and distance > approachDistance and facing and Movement.CanPursue(actor, target, action.Reach) then
        state.Dodge = 0
        self.Native.Strafe(actor, 0, 1, delta)
    elseif not self:Evade(actor, state, distance, delta, think, angle) then
        self.Native.StopMoving(actor)
    end

    return facing
end

return Movement
