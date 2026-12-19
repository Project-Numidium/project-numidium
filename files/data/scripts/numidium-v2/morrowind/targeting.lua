local meleeRadius = 8
local projectileRadius = 1
local maximumRange = 4096
local touchReach = 192

local Targeting = {}
Targeting.__index = Targeting

function Targeting.new(native)
    local self = setmetatable({}, Targeting)
    self.Native = native
    self.Vector3 = native.Vector3
    self.Ray = native.Ray

    return self
end

function Targeting.SightHeight(object, fallback)
    local height = object.CollisionHeight

    -- The eye is 90% of the way from the collision center to the top.
    return if height then height * 0.95 else fallback
end

function Targeting.IsFacing(actor, target, tolerance)
    if not target or not target.IsValid or target.Parent ~= actor.Parent then
        return false
    end

    local offset = target.Position - actor.Position
    local forward = actor.Transform.ForwardVector
    local dot = forward.X * offset.X + forward.Y * offset.Y
    local cross = forward.X * offset.Y - forward.Y * offset.X

    return dot > 0 and math.abs(math.atan2(cross, dot)) <= tolerance
end

-- Player input supplies no target. AI and trusted SERVER calls may aim at a world object.
-- Aiming at an object never bypasses collision with something in front of it.
function Targeting:Aim(actor, intended)
    local origin = actor.Position + self.Vector3.new(0, 0, Targeting.SightHeight(actor, 70))
    local direction = actor.Transform.ForwardVector

    if intended and intended ~= actor and intended.IsValid and self.Native.CanInteract(actor, intended) then
        local height = if intended:IsA('Actor') then intended.CollisionHeight * 0.6 else 0
        local delta = intended.Position + self.Vector3.new(0, 0, height) - origin

        if delta.Magnitude > 0 then
            direction = delta.Unit
        end
    end

    return origin, direction
end

function Targeting:Trace(actor, origin, direction, distance, radius)
    local physics = actor.Parent and actor.Parent.Physics
    local options = {
        IgnoreActors = false,
        Observer = actor,
        Exclude = { actor },
    }

    if not physics or distance <= 0 then
        return nil
    end

    if radius then
        return physics:Spherecast(origin, origin + direction * distance, radius, options)
    end

    return physics:Raycast(self.Ray.new(origin, direction, distance), options)
end

function Targeting:Melee(actor, intended, reach)
    local origin, direction = self:Aim(actor, intended)
    local hit = self:Trace(actor, origin, direction, reach, meleeRadius)

    return if hit then hit.Object else nil
end

function Targeting:Touch(actor, intended)
    local origin, direction = self:Aim(actor, intended)
    local hit = self:Trace(actor, origin, direction, touchReach)

    return if hit then hit.Object else nil
end

-- Store scalar fields alongside the existing saved combat effects. The flight belongs
-- to the caster and has a fixed trajectory even if the original target moves.
function Targeting:Launch(actor, intended, effect, speed)
    local origin, direction = self:Aim(actor, intended)

    effect.Projectile = true
    effect.Cell = actor.Parent.Id
    effect.X, effect.Y, effect.Z = origin.X, origin.Y, origin.Z
    effect.DX, effect.DY, effect.DZ = direction.X, direction.Y, direction.Z
    effect.Speed = speed
    effect.RangeLeft = maximumRange
end

function Targeting:Advance(actor, effect, delta)
    if not effect.RangeLeft or not actor.Parent then
        return true
    end

    if actor.Parent.Id ~= effect.Cell then
        local exterior = '^cell:Esm3ExteriorCell:'

        if not actor.Parent.Id:match(exterior) or not effect.Cell:match(exterior) then
            return true
        end
    end

    local origin = self.Vector3.new(effect.X, effect.Y, effect.Z)
    local direction = self.Vector3.new(effect.DX, effect.DY, effect.DZ)
    local distance = math.min(effect.RangeLeft, effect.Speed * delta)
    local hit = self:Trace(actor, origin, direction, distance, projectileRadius)

    if hit then
        return true, hit.Object
    end

    local position = origin + direction * distance

    effect.X, effect.Y, effect.Z = position.X, position.Y, position.Z
    effect.RangeLeft -= distance
    return effect.RangeLeft <= 0
end

return Targeting
