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

function Movement:Authorized(door)
    local actor = self.Actor.Object
    if not door:GetAttribute('Locked') then
        return true
    end
    local owner = door:GetAttribute('OwnerId')
    local key = door:GetAttribute('KeyId')

    return (owner and (actor.Record.RecordId == owner or self.Actor.Factions:GetRank(owner) >= 0))
        or (key and self.Actor:HasItem(key))
end

function Movement:OpenDoor(destination)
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

    if not door or not door:IsA('Door') or door:GetAttribute('Disabled') then
        return
    end
    if door.IsMoving then
        return door
    end
    if not door.IsOpen and self:Authorized(door) then
        local target = {Form = tonumber(door.Id)}
        if door:GetAttribute('Teleport') then
            local cell = world.Services.WorldService:GetObjectById('cell:' .. (door:GetAttribute('DestinationCellId') or ''))
            if cell ~= actor.Parent or not door:GetAttribute('DestinationX') then
                return
            end
            local point = Vector3.new(door:GetAttribute('DestinationX'), door:GetAttribute('DestinationY'),
                door:GetAttribute('DestinationZ'))
            if (point - destination).Magnitude >= direction.Magnitude then
                return
            end
            if world.Bridge:Activate(self.Actor, target)
                and world.Simulation:RelocateActor(actor, point, cell, door:GetAttribute('DestinationYaw')) then
                return door, true
            end
        elseif world.Bridge:Activate(self.Actor, target) then
            door:SetAttribute('Locked', false, true)
            door:SetAttribute('LockLevel', 0, true)
            door.IsOpen = true
            return door
        end
    end
end

function Movement:Walk(marker, delta, point, radius, moving)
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
        route = {Marker = marker, Position = actor.Position, Wait = 0, Pathgrid = not moving}
        self.Route = route
    end

    route.Wait += delta
    route.Probe = (route.Probe or 0) - delta
    if route.Probe <= 0 then
        route.Probe = 0.25
        local door, traveled = self:OpenDoor(point)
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
        actor:SetAttribute('Running', false, true)
    end

    local record = actor.Record
    local creature = record:IsA('TES4CreatureRecord')
    local speed = world.Speed({
        Creature = creature,
        Speed = actor:GetAttribute('Speed') or record.Speed,
        SkillSource = actor,
        Equipment = actor.Equipment and actor.Equipment:GetRecords(),
        Encumbrance = actor:GetAttribute('Encumbrance'),
    }, actor:GetAttribute('Running'), actor:GetAttribute('Sneaking'), actor:GetAttribute('Stance') == 'Weapon',
        actor:GetAttribute('Swimming'))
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
