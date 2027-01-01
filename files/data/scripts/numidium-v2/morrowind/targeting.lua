local Projectiles = ...
local gravity = -9.8 * 64 * 0.1
local touchReach = 192

local Targeting = {}
Targeting.__index = Targeting

function Targeting.new(combat)
    local self = setmetatable({}, Targeting)
    local native = combat.Native

    self.Combat = combat
    self.Native = native
    -- The game settings encode sines multiplied by 90, not angles in degrees.
    self.HorizontalTolerance = (combat.Settings.fcombatanglexy or 60) / 90
    self.VerticalTolerance = (combat.Settings.fcombatanglez or 60) / 90
    self.Vector3 = native.Vector3
    self.Ray = native.Ray
    self.LaunchEvent = native.ReplicationService:CreateEvent('Numidium.ProjectileLaunch')
    self.ImpactEvent = native.ReplicationService:CreateEvent('Numidium.ProjectileImpact')
    local release = native.ReplicationService:CreateEvent('Numidium.ReleaseAttachment')
    release.OnServerEvent:Connect(function(player, sequence, x, y, z, firstPerson, released)
        local actor = player.Actor
        local attack = actor and combat.Attacks.Active[actor]
        if not attack or not attack.Ranged or attack.Hit or type(sequence) ~= 'number'
            or (attack.ReleaseSequence and sequence ~= attack.ReleaseSequence)
            or (not attack.ReleaseSequence and sequence <= (actor:GetAttribute('LastCombatRequest') or 0))
            or type(x) ~= 'number' or type(y) ~= 'number' or type(z) ~= 'number'
            or type(firstPerson) ~= 'boolean' or type(released) ~= 'boolean'
            or not (x * x + y * y + z * z < 256 * 256) then
            return
        end

        -- The input and event queues can drain in either order. Only the accepted
        -- release of this attack can use the local player's pose.
        attack.ReportSequence = sequence
        attack.ReportOffset = self.Vector3.new(x, y, z)
        attack.FirstPerson = firstPerson
        attack.AtRelease = released
    end)
    self.Viewers = setmetatable({}, { __mode = 'k' })
    self.Motion = setmetatable({}, { __mode = 'k' })
    self.Steps = {}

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

function Targeting:AttackDirection(actor, melee)
    if actor.ClassName ~= 'Actor' then
        return actor.Transform.ForwardVector
    end

    -- Player pitch is local to the view. The generic ESM transform pitches about
    -- world X instead. Melee tests yaw separately even when looking straight down.
    local angles = actor.Rotation:ToEulerAngles()
    local horizontal = if melee then 1 else math.cos(angles.X)

    return self.Vector3.new(horizontal * math.sin(angles.Z), horizontal * math.cos(angles.Z), -math.sin(angles.X))
end

-- Player input supplies no target. AI and trusted SERVER calls may aim at a world object.
-- Aiming at an object never bypasses collision with something in front of it.
function Targeting:Aim(actor, intended)
    local origin = actor.Position + self.Vector3.new(0, 0, Targeting.SightHeight(actor, 70))
    local direction = self:AttackDirection(actor)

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

function Targeting.SharesSpace(actor, target)
    local cell, other = actor.Parent, target.Parent

    return cell == other or (cell and other and cell:GetAttribute('GridX') ~= nil
        and other:GetAttribute('GridX') ~= nil)
end

function Targeting:BodyHeight(actor)
    local height = actor.CollisionHeight

    if actor:IsA('Creature') then
        return height
    end

    local raceId = actor:GetAttribute('Race') or (actor.Morrowind and actor.Morrowind.RaceId)
    local race = raceId and self.Combat.Magic.Records.Races:Get(raceId)

    if not race then
        return height
    end

    local female = actor:GetAttribute('Female')

    if female == nil and actor.Record then
        female = actor.Record.IsFemale
    end

    return height * (if female then race.FemaleHeight else race.MaleHeight)
end

-- Check the body from feet to head. A weapon can connect without the crosshair
-- intersecting a narrow slice of the target at the attacker's eye height.
function Targeting:InArc(actor, target, offset, forward)
    local dot = forward.X * offset.X + forward.Y * offset.Y
    local cross = forward.X * offset.Y - forward.Y * offset.X

    if dot <= 0 or math.abs(cross) > self.HorizontalTolerance * math.sqrt(dot * dot + cross * cross) then
        return false
    end

    if actor.IsFlying or actor.IsSwimming then
        return true
    end

    local pitch = if actor.ClassName == 'Actor' then forward.Z else 0
    local feet = offset - self.Vector3.new(0, 0, self:BodyHeight(actor) * 0.85)
    local head = feet + self.Vector3.new(0, 0, self:BodyHeight(target))

    return pitch - head.Unit.Z <= self.VerticalTolerance and pitch - feet.Unit.Z >= -self.VerticalTolerance
end

-- AI checks reach before turning towards an opponent. Facing is checked on impact.
function Targeting:CanReach(actor, target, reach)
    if not target or not target.IsValid or target == actor or not target:IsA('Actor')
        or target:GetAttribute('Dead') or target:GetAttribute('Disabled') or not Targeting.SharesSpace(actor, target) then
        return false
    end

    local offset = target.Position - actor.Position

    return math.abs(offset.Z) < reach and offset.Magnitude - actor.CollisionHalfDepth - target.CollisionHalfDepth < reach
        and self.Native.CanInteract(actor, target) and self.Combat.HasLineOfSight(actor, target)
end

function Targeting:Melee(actor, intended, reach)
    local forward = self:AttackDirection(actor, true)

    if actor.ClassName ~= 'Actor' then
        if self:CanReach(actor, intended, reach) and self:InArc(actor, intended, intended.Position - actor.Position, forward) then
            return intended
        end

        return nil
    end

    local closest = nil
    local bestDistance = reach
    local origin = actor.Position
    local depth = actor.CollisionHalfDepth

    for _, target in self.Combat.Actors do
        if actor == target or not target.IsValid or target:GetAttribute('Dead') then
            continue
        end

        local offset = target.Position - origin
        local distance = offset.Magnitude - depth - target.CollisionHalfDepth

        if distance >= bestDistance or math.abs(offset.Z) >= reach or not Targeting.SharesSpace(actor, target) then
            continue
        end

        if self.Native.CanInteract(actor, target) and self:InArc(actor, target, offset, forward)
            and self.Combat.HasLineOfSight(actor, target) then
            closest = target
            bestDistance = distance
        end
    end

    return closest
end

function Targeting:Touch(actor, intended)
    local origin, direction = self:Aim(actor, intended)
    local hit = self:Trace(actor, origin, direction, touchReach)

    return if hit then hit.Object else nil
end

-- Keep aim prediction local to the simulation. Never steer a projectile after release.
function Targeting:Track(delta)
    for _, actor in self.Combat.Actors do
        local motion = self.Motion[actor] or {}
        local position = actor.Position

        if motion.Position and delta > 0 then
            local velocity = (position - motion.Position) / delta
            motion.Velocity = if velocity.Magnitude < 2000 then velocity else nil
        end

        motion.Position = position
        self.Motion[actor] = motion
    end
end

local function MeshPath(model)
    if not model or model == '' then
        return nil
    end

    return 'meshes/' .. string.lower(model):gsub('\\', '/'):gsub('^meshes/', '')
end

function Targeting:SampleRelease(attack, height, firstPerson)
    local AnimationService = self.Combat.Animation
    local path, keys = attack.Path, attack.Keys
    if firstPerson then
        path = 'meshes/xbase_anim.1st.kf'
        keys = AnimationService:GetAnimationKeys(path, attack.Group)
    end
    local time = keys['shoot release']
    if not time or not path then
        return nil
    end

    local actor = attack.Actor
    local skeleton
    local scale = actor:GetAttribute('Scale') or 1
    if actor:IsA('Creature') then
        local stats = self.Native.Stats(actor)
        skeleton = MeshPath(stats.Model) or MeshPath(actor.Record and actor.Record.Model)
        scale *= (actor.Record and actor.Record.Scale) or 1
    else
        local raceId = actor:GetAttribute('Race') or (actor.Morrowind and actor.Morrowind.RaceId)
        local race = raceId and self.Combat.Magic.Records.Races:Get(raceId)
        local female = actor:GetAttribute('Female')
        if female == nil and actor.Record then
            female = actor.Record.IsFemale
        end
        skeleton = if race and bit32.btest(race.Flags, 2) then 'meshes/base_animkna.nif'
            elseif female then 'meshes/base_anim_female.nif' else 'meshes/base_anim.nif'
        if firstPerson then
            skeleton = skeleton:gsub('%.nif$', '.1st.nif')
        else
            skeleton = MeshPath(actor.Record and actor.Record.Model) or skeleton
        end
        scale *= height / actor.CollisionHeight
    end
    if not skeleton then
        return nil
    end

    local kind = attack.Data.Type
    local function Sample(model)
        if kind == 11 then
            return AnimationService:SampleAttachment(path, time, model, 'Weapon Bone')
        end

        local bone = if kind == 9 then 'Bip01 Arrow' else 'ArrowBone'
        local point = AnimationService:SampleAttachment(path, time, model, bone)
        local weapon = not point and MeshPath(attack.Weapon.Record and attack.Weapon.Record.Model)
        if weapon then
            -- Weapon mesh controllers use time relative to the first key of the group.
            local start = time
            for _, key in keys do
                start = math.min(start, key)
            end
            if kind == 9 then
                point = AnimationService:SampleAttachment(path, time, model, 'Weapon Bone Left', weapon, 'ArrowBone', time - start)
            end
            point = point or AnimationService:SampleAttachment(path, time, model, 'Weapon Bone', weapon, 'ArrowBone', time - start)
        end
        return point
    end

    -- Bipedal creatures can borrow a humanoid clip while keeping their own skeleton.
    local model = skeleton:gsub('([^/]+)$', 'x%1')
    local point = Sample(model)
    if not point then
        model = skeleton
        point = Sample(model)
    end
    if not point then
        return nil
    end

    local angles = actor.Rotation:ToEulerAngles()
    local sin, cos = math.sin(angles.Z), math.cos(angles.Z)
    -- First person rotates at the neck. Third person divides pitch between spine controllers.
    if angles.X ~= 0 then
        local joints = if firstPerson then {'Bip01 Neck'} else {'Bip01 Spine2', 'Bip01 Spine1'}
        local s, c = math.sin(angles.X / #joints), math.cos(angles.X / #joints)
        for _, bone in joints do
            local pivot = AnimationService:SampleAttachment(path, time, model, bone)
            if pivot then
                local offset = point - pivot
                point = pivot + self.Vector3.new(offset.X, offset.Y * c + offset.Z * s, offset.Z * c - offset.Y * s)
            end
        end
    end
    local root = AnimationService:SampleAttachment(path, time, model, 'Bip01')
        or AnimationService:SampleAttachment(path, time, model, 'Root Bone')
    if root then
        point -= self.Vector3.new(root.X, root.Y, 0)
    end
    return self.Vector3.new(point.X * cos + point.Y * sin, point.Y * cos - point.X * sin, point.Z) * scale
end

function Targeting:ReleasePoint(attack)
    local actor = attack.Actor
    local height = self:BodyHeight(actor)
    local matches = attack.ReleaseSequence and attack.ReleaseSequence == attack.ReportSequence
    local firstPerson = matches and attack.FirstPerson
    local sampled = self:SampleRelease(attack, height, firstPerson)
    if firstPerson and not sampled then
        sampled = self:SampleRelease(attack, height, false)
    end
    -- The longbow's animated ArrowBone reaches over 96 units forward at release.
    -- Bound the entire sweep about the torso so steep pitch works in both directions.
    local pivot = self.Vector3.new(0, 0, height * 0.75)
    local reach = height * 0.85 + actor.CollisionHalfDepth
    local function InBounds(offset)
        return offset and (offset - pivot).Magnitude <= reach
    end

    if not InBounds(sampled) then
        sampled = nil
    end
    local reported = attack.ReportOffset
    -- Never substitute an earlier draw pose for a known release key.
    if matches and (attack.AtRelease or not sampled) and InBounds(reported) then
        local expected = sampled or self.Vector3.new(0, 0, height * 0.85)
        if (reported - expected).Magnitude <= math.min(32, height * 0.4) then
            return actor.Position + reported
        end
    end
    return sampled and actor.Position + sampled
end

function Targeting:ProjectileAim(actor, intended, speed, magic, attachment)
    local height = self:BodyHeight(actor)
    local origin = attachment or actor.Position + self.Vector3.new(0, 0,
        height * (if magic or actor.ClassName ~= 'Actor' then 0.75 else 0.95))

    local direction = self:AttackDirection(actor)

    if intended and intended ~= actor and intended.IsValid and self.Native.CanInteract(actor, intended) then
        local offset = intended.Position - origin

        if intended:IsA('Actor') then
            offset += self.Vector3.new(0, 0, self:BodyHeight(intended) * 0.5)
        end

        local aim = offset
        local motion = self.Motion[intended]
        local velocity = motion and motion.Velocity

        if magic and velocity and velocity.Magnitude > 30 and offset.Magnitude > 512 then
            local horizontal = self.Vector3.new(velocity.X, velocity.Y, 0)
            if horizontal.Magnitude > 0 then
                for _ = 1, 2 do
                    aim = offset + horizontal.Unit * (velocity.Magnitude * 1.25 * aim.Magnitude / speed)
                end
            end
        end

        if aim.Magnitude > 0 then
            direction = aim.Unit
        end
    end

    return origin, direction
end

function Targeting:Options(actor)
    local exclude = { actor }
    local targets = self.Combat.AI.Targets

    if actor.ClassName ~= 'Actor' and targets.Threats[actor] then
        for _, other in self.Combat.Actors do
            if other ~= actor and not targets:Remembers(actor, other) then
                table.insert(exclude, other)
            end
        end
    end

    return { IgnoreActors = false, Observer = actor, Exclude = exclude }
end

-- Only the initial conditions and terminal contact cross the network. A player
-- entering the area later receives the current trajectory for its remaining life.
function Targeting:Publish(actor, key, effect)
    if not effect.Visual then
        return
    end

    local slots = self.Viewers[actor] or {}
    self.Viewers[actor] = slots
    local viewers = slots[key] or {}
    slots[key] = viewers

    for player, viewer in viewers do
        if not player.IsValid or not viewer.IsValid or not Targeting.SharesSpace(actor, viewer)
            or (actor ~= viewer and not self.Native.CanInteract(actor, viewer)) then
            viewers[player] = nil
            if player.IsValid then
                pcall(self.ImpactEvent.FireClient, self.ImpactEvent, player, actor, key, 'Expired',
                    effect.X, effect.Y, effect.Z, '')
            end
        end
    end

    for _, viewer in self.Combat.Players do
        local player = self.Native.PlayerForActor(viewer)
        if not player or viewers[player] or (actor ~= viewer and (not Targeting.SharesSpace(actor, viewer)
            or not self.Native.CanInteract(actor, viewer))) then
            continue
        end

        local motion = string.format('%.9g %.9g %.9g %.9g %.9g %.9g', effect.VX, effect.VY, effect.VZ,
            effect.Gravity, effect.FlightTime, effect.Age)

        if pcall(self.LaunchEvent.FireClient, self.LaunchEvent, player, actor, key, effect.Visual,
            effect.X, effect.Y, effect.Z, motion, not effect.Damage) then
            viewers[player] = viewer
        end
    end
end

function Targeting:Finish(actor, key, effect, contact)
    local slots = self.Viewers[actor]
    local viewers = slots and slots[key]

    if not viewers then
        return
    end

    slots[key] = nil
    local kind = if not contact then 'Expired' elseif contact.Plane then 'Water' else 'Hit'

    for player in viewers do
        pcall(self.ImpactEvent.FireClient, self.ImpactEvent, player, actor, key, kind,
            effect.X, effect.Y, effect.Z, effect.Areas or '')
    end
end

local function Store(effect, flight)
    local position, velocity = flight.Position, flight.Velocity
    effect.X, effect.Y, effect.Z = position.X, position.Y, position.Z
    effect.VX, effect.VY, effect.VZ = velocity.X, velocity.Y, velocity.Z
    effect.FlightTime = flight.Remaining
end

function Targeting:Launch(actor, intended, effect, speed, attachment)
    local origin, direction = self:ProjectileAim(actor, intended, speed, not effect.Damage, attachment)
    local water = actor.Parent:GetAttribute('WaterLevel')

    effect.Projectile = true
    effect.WorldScoped = true
    effect.Cell = actor.Parent.Id
    effect.Gravity = if effect.Damage then gravity else 0
    effect.Age = 0
    local contact

    if water and origin.Z <= water and not effect.Damage then
        return nil, true
    elseif effect.Damage then
        local physics = actor.Parent.Physics
        local options = self:Options(actor)
        if not attachment then
            origin += direction * math.min(64, actor.CollisionHalfDepth)
        elseif physics then
            -- A lateral attachment must not let the shooter reach around a wall.
            local chest = actor.Position + self.Vector3.new(0, 0, self:BodyHeight(actor) * 0.75)
            if (origin - chest).Magnitude > 0.001 then
                contact = physics:Raycast(chest, origin, options)
            end
        end
        contact = contact or (physics and physics:Raycast(origin - direction * 64, origin, options))
        if contact then
            origin = contact.Position
        elseif water and origin.Z <= water then
            contact = { Plane = true, Position = origin }
        end
    end

    local flight = Projectiles:Create(origin, direction * speed, self.Vector3.new(0, 0, effect.Gravity),
        effect.Radius or 1, 72000 / speed)
    Store(effect, flight)
    return contact
end

function Targeting:Advance(actor, key, effect, delta)
    if not actor.Parent or (not effect.Damage and actor:GetAttribute('Dead')) then
        return true
    end

    if actor.Parent.Id ~= effect.Cell then
        local exterior = '^cell:Esm3ExteriorCell:'

        if not actor.Parent.Id:match(exterior) or not effect.Cell:match(exterior) then
            return true
        end
    end

    -- Migrate flights saved before velocity and acceleration were stored.
    if not effect.FlightTime and effect.RangeLeft then
        effect.FlightTime = effect.RangeLeft / effect.Speed
        effect.VX, effect.VY, effect.VZ = effect.DX * effect.Speed, effect.DY * effect.Speed, effect.DZ * effect.Speed
        effect.Gravity = if effect.Damage then gravity else 0
        effect.Age = 0
    end

    if not effect.FlightTime or effect.FlightTime <= 0 then
        return true
    end

    self:Publish(actor, key, effect)
    local flight = Projectiles:Create(self.Vector3.new(effect.X, effect.Y, effect.Z),
        self.Vector3.new(effect.VX, effect.VY, effect.VZ), self.Vector3.new(0, 0, effect.Gravity),
        effect.Radius or 1, effect.FlightTime)
    local start = table.clone(flight)
    local contact, elapsed = Projectiles:Advance(flight, delta, actor.Parent.Physics, self:Options(actor),
        actor.Parent:GetAttribute('WaterLevel'))

    Store(effect, flight)
    effect.Age += delta
    table.insert(self.Steps, {
        Actor = actor, Key = key, Effect = effect, Start = start, Elapsed = elapsed,
        Contact = contact, Finished = contact ~= nil or flight.Remaining <= 0,
    })
    return false
end

local function Intercept(step, time)
    local point = Projectiles:Sample(step.Start, time)

    step.Effect.X, step.Effect.Y, step.Effect.Z = point.X, point.Y, point.Z
    step.Contact = { Position = point }
    step.Finished = true
    step.Intercepted = true
end

-- Resolve crossing trajectories before applying any impacts. A wall reached
-- earlier in the same tick truncates the interval in which interception is possible.
function Targeting:ResolveFlights()
    local steps = self.Steps
    local contacts = {}
    local targets = self.Combat.AI.Targets

    for index, first in steps do
        local actor = first.Actor
        for other = index + 1, #steps do
            local second = steps[other]
            local enemy = second.Actor
            if actor == enemy or not Targeting.SharesSpace(actor, enemy) or not self.Native.CanInteract(actor, enemy)
                or (targets.Threats[actor] and not targets:Remembers(actor, enemy))
                or (targets.Threats[enemy] and not targets:Remembers(enemy, actor)) then
                continue
            end

            local time = Projectiles:ContactTime(first.Start, second.Start, math.min(first.Elapsed, second.Elapsed))
            if time then
                table.insert(contacts, { First = first, Second = second, Time = time })
            end
        end
    end

    table.sort(contacts, function(a, b) return a.Time < b.Time end)
    for _, contact in contacts do
        if not contact.First.Intercepted and not contact.Second.Intercepted then
            Intercept(contact.First, contact.Time)
            Intercept(contact.Second, contact.Time)
        end
    end

    for _, step in steps do
        if step.Finished then
            self.Native.Save(step.Actor, step.Key, nil, true)
            self.Combat:FinishProjectile(step.Actor, step.Key, step.Effect, step.Contact)
        else
            self.Native.Save(step.Actor, step.Key, step.Effect, false)
        end
    end
    table.clear(steps)
end

return Targeting
