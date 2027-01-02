local Movement = {}
Movement.__index = Movement

function Movement.new(actor)
    return setmetatable({Actor = actor}, Movement)
end

function Movement.CreateSpeed(records)
    return MovementSpeed.Create(setmetatable({}, {
        __index = function(_, name)
            local setting = records:GetRecord(name)
            return setting and setting.Value
        end,
    }))
end

function Movement:Turn(point, delta, speed)
    return self.Actor.World.Services.ActorMovementService:TurnTowards(self.Actor.Object, point, delta, speed)
end

function Movement:FaceHeading(yaw, delta)
    local forward = self.Actor.World.Vector.new(math.sin(yaw), math.cos(yaw), 0)
    local remaining = self:Turn(self.Actor.Object.Position + forward * 128, delta, 90)
    return remaining ~= nil and remaining <= math.rad(1)
end

function Movement:Authorized(door)
    local actor = self.Actor.Object
    if not door.Locked then
        return true
    end
    local owner = door.OwnerId
    local key = door.KeyId

    return (owner and (actor.Record.RecordId == owner or self.Actor.Factions:GetRank(owner) >= 0))
        or (key and self.Actor:HasItem(key))
end

function Movement:OpenDoor(destination, activationTarget)
    local actor = self.Actor.Object
    local world = self.Actor.World
    local Vector3 = world.Vector
    local direction = destination - actor.Position
    local length = math.sqrt(direction.X ^ 2 + direction.Y ^ 2)
    if length < 1 then
        return
    end
    local start = actor.Position + Vector3.new(0, 0, 64)
    local ahead = Vector3.new(direction.X, direction.Y, 0) * math.min(1, 160 / length)
    local hit = actor.Parent.Physics:Raycast(start, start + ahead, {Observer = actor})
    local door = hit and hit.Object

    if not door or door == activationTarget or not door:IsA('Door') or door.IsDisabled then
        return
    end
    return self:UseDoor(door, destination)
end

-- A route only uses a teleport if it shortens the trip. A package may
-- instead explicitly name the door as its interaction target.
function Movement:UseDoor(door, destination)
    local actor = self.Actor.Object
    local world = self.Actor.World
    local Vector3 = world.Vector

    if door.IsMoving or door.IsOpen then
        return door
    end
    if self:Authorized(door) then
        local target = {Form = tonumber(door.Id)}
        if door.Teleport then
            local cell = world.Services.WorldService:GetObjectById('cell:' .. (door.DestinationCellId or ''))
            if cell ~= actor.Parent or not door.DestinationX then
                return
            end
            local point = Vector3.new(door.DestinationX, door.DestinationY,
                door.DestinationZ)
            if destination and (point - destination).Magnitude >= (destination - actor.Position).Magnitude then
                return
            end
            if not world.Bridge:Activate(self.Actor, target) then
                return door
            end
            if world.Simulation:RelocateActor(actor, point, cell, door.DestinationYaw) then
                return door, true
            end
        elseif not world.Bridge:Activate(self.Actor, target) then
            return door
        else
            ObjectFields.Write(door, ObjectFields.Lock.Locked, false)
            ObjectFields.Write(door, ObjectFields.Lock.LockLevel, 0)
            door.IsOpen = true
            return door
        end
    end
end

-- Prefer the local navmesh for a short clear approach. Keep collision and
-- floor checks in the normal mover, with the pathgrid available on stalls.
function Movement:ClearApproach(point)
    local actor = self.Actor.Object
    local offset = point - actor.Position
    if offset.Magnitude > 192 or math.abs(offset.Z) > 32 then
        return false
    end
    local lift = self.Actor.World.Vector.new(0, 0, actor.CollisionHeight * 0.5)
    return not actor.Parent.Physics:Spherecast(actor.Position + lift, point + lift,
        actor.CollisionRadius, {Observer = actor})
end

function Movement:CanReach(object, reach)
    local actor = self.Actor.Object
    local Vector3 = self.Actor.World.Vector
    local eyes = actor.Position + Vector3.new(0, 0, actor.CollisionHeight * 0.875)
    local point = object.Position
    local hit = actor:RaycastInteraction(eyes, point)
    if not hit then
        return (point - eyes).Magnitude <= reach
    end
    if hit.Object == object then
        return hit.Distance <= reach
    end

    -- A wall switch's pivot can be inside the wall. Compare a point on
    -- the interaction mesh with the first surface on the same sightline.
    if object:IsA('Activator') then
        local options = {Visual = true, Observer = actor, Include = {object}}
        for _, height in {16, 32, 48, 64} do
            local sample = point + Vector3.new(0, 0, height)
            local surface = actor.Parent.Physics:Raycast(eyes, sample, options)
            if surface and surface.Distance <= reach then
                local first = actor:RaycastInteraction(eyes, sample)
                if not first or first.Object == object or (not first.Object and surface.Distance - first.Distance <= 1) then
                    return true
                end
            end
        end
    end
    return false
end

function Movement:Walk(marker, delta, point, radius, moving, activationTarget)
    local actor = self.Actor.Object
    local world = self.Actor.World
    local Vector3 = world.Vector
    local movement = world.Services.ActorMovementService
    if not point then
        return false
    end

    local distance = (actor.Position - point).Magnitude

    if distance < (radius or 46) then
        self.Route = nil
        return true
    end

    local route = self.Route
    local restart = not route or route.Marker ~= marker

    if restart then
        local pathgrid = not moving
        if activationTarget then
            pathgrid = not self:ClearApproach(point)
        end
        route = {Marker = marker, Position = actor.Position, Goal = point, Wait = 0, Pathgrid = pathgrid}
        self.Route = route
    elseif moving and (point - route.Goal).Magnitude > math.max(32, (radius or 46) * 0.5) then
        route.Goal = point
        route.Probe = 0
        restart = true
    end

    route.Wait += delta
    route.Probe = (route.Probe or 0) - delta
    if route.Probe <= 0 then
        route.Probe = 0.25
        local door, traveled = self:OpenDoor(point, activationTarget)
        if traveled then
            self.Route = nil
            return false
        end
        route.Door = door
    end
    if route.Door and route.Door.IsValid and route.Door.IsMoving then
        return false
    end

    if (actor.Position - route.Position).Magnitude > 48 then
        route.Position = actor.Position
        route.Wait = 0
    elseif route.Wait >= 2 then
        route.Wait = 0
        route.Pathgrid = not route.Pathgrid
        restart = true
    end

    -- A package walks unless the actor explicitly requests a run.
    if actor:GetAttribute('Running') == nil then
        ObjectFields.Write(actor, ObjectFields.Movement.IsRunning, false)
    end

    local record = actor.Record
    local motion = actor.Movement
    local creature = record:IsA('TES4CreatureRecord')
    local speed = world.Speed({
        Creature = creature,
        Speed = actor.Attributes.Speed or record.Speed,
        SkillSource = actor,
        Equipment = actor.Equipment and actor.Equipment:GetRecords(),
        Encumbrance = motion.LoadRatio,
    }, motion.IsRunning, motion.IsSneaking, motion.Stance == 'Weapon', motion.IsSwimming)
    if speed > 0 then
        local moved = world.Move(actor, point, delta, speed, false, speed, 3, 6, route.Pathgrid, restart)
        -- A drop between two disconnected walkable surfaces may end an authored
        -- path just above its goal. Walk off the edge only toward supported ground.
        local drop = actor.Position.Z - point.Z
        if moved == nil and distance < 512 and drop > 32 and drop < 256 then
            local lift = Vector3.new(0, 0, 48)
            local ground = actor.Parent.Physics:Raycast(point + lift, point - lift)
            local angle = movement:TurnTowards(actor, point, delta, 180)
            if ground and angle and angle < 0.25 then
                movement:MoveRelative(actor, Vector3.new(0, speed, 0), delta)
            end
        end
    end
    return false
end

return table.freeze(Movement)
