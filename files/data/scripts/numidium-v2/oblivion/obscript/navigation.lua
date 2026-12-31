return function(vm, Move)
    local Simulation, Vector3 = vm.Simulation, vm.Vector3
    -- Follow authored paths first. If progress stops, discard stale corners and retry
    -- against the live navigation mesh. A blocked actor must never skip a locked gate.
    local movementSpeed = MovementSpeed.Create(setmetatable({}, {
        __index = function(_, name)
            local setting = vm.Records:GetRecord(name)
            return setting and setting.Value
        end,
    }))
    local routes = {}
    local function Walk(actor, marker, delta, point, radius, moving)
        if not point then
            return false
        end

        local distance = (actor.Position - point).Magnitude

        if distance < (radius or 46) then
            routes[actor.Id] = nil
            return true
        end

        local route = routes[actor.Id]
        local restart = not route or route.Marker ~= marker

        if restart then
            route = {Marker = marker, Position = actor.Position, Wait = 0, Pathgrid = not moving}
            routes[actor.Id] = route
        end

        route.Wait += delta
        route.Probe = (route.Probe or 0) - delta
        if route.Probe <= 0 then
            route.Probe = 0.25
            local door, traveled = Packages.OpenDoor(vm, actor, point, Vector3)
            if traveled then
                routes[actor.Id] = nil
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
        local speed = movementSpeed({
            Creature = creature,
            Speed = actor:GetAttribute('Speed') or record.Speed,
            SkillSource = actor,
            Equipment = actor.Equipment and actor.Equipment:GetRecords(),
            Encumbrance = actor:GetAttribute('Encumbrance'),
        }, actor:GetAttribute('Running'), actor:GetAttribute('Sneaking'), actor:GetAttribute('Stance') == 'Weapon',
            actor:GetAttribute('Swimming'))
        if speed > 0 then
            local moved = Move(actor, point, delta, speed, false, speed, 3, 6, route.Pathgrid, restart)
            -- A drop between two disconnected walkable surfaces may end an authored
            -- path just above its goal. Walk off the edge only toward supported ground.
            local drop = actor.Position.Z - point.Z
            if moved == nil and distance < 512 and drop > 32 and drop < 256 then
                local lift = Vector3.new(0, 0, 48)
                local ground = actor.Parent.Physics:Raycast(point + lift, point - lift)
                local angle = Simulation:TurnTowards(actor, point, delta, 180)
                if ground and angle and angle < 0.25 then
                    Simulation:MoveRelative(actor, Vector3.new(0, speed, 0), delta)
                end
            end
        end
        return false
    end

    return Walk
end
