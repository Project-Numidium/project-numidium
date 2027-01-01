-- Evaluate PKID in plugin priority order. Reuse the selected package until the
-- next evaluation so pathfinding and OnPackageDone have a stable identity.
local Packages = {}
local find, follow, escort, travel, activate, dialogue = 0, 1, 2, 6, 8, 9
local nearReference, currentLocation, editorLocation = 0, 2, 3

local monthLengths = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}

function Packages.Scheduled(clock, package)
    local month = clock:GetAttribute('Month')
    local date = clock:GetAttribute('Day')
    local hour = clock:GetAttribute('Hour')
    local days = clock:GetAttribute('DaysPassed')
    local start = package.Hour or -1
    if start >= 0 then
        local elapsed = (hour - start) % 24
        if (package.Duration or 0) > 0 and elapsed >= package.Duration then
            return false
        end
        if hour < start then
            days -= 1
            date -= 1
            if date == 0 then
                month = (month - 2) % 12 + 1
                date = monthLengths[month]
            end
        end
    end
    local m = package.Month or -1
    if m >= 0 and m ~= month - 1 and m ~= 12 + math.floor(((month - 3) % 12) / 3) then
        return false
    end
    if (package.Date or 0) > 0 and package.Date ~= date then
        return false
    end
    local day = (days - 1) % 7
    local w = package.Weekday or -1
    return w < 0 or w == day or (w == 7 and day >= 1 and day <= 5) or (w == 8 and (day == 0 or day == 6))
        or (w == 9 and day % 2 == 1) or (w == 10 and (day == 2 or day == 4))
end

function Packages.Select(vm, actor)
    local revision = vm.PackageRevision or 0
    local now = vm.Clock:GetAttribute('Seconds') or 0
    if actor.Revision == revision and now < (actor.ReevaluateAt or 0) and actor.Listener == vm.Player then
        return actor.Package
    end
    actor.Revision = revision
    local previous = actor.Package
    actor.Listener = vm.Player
    actor.ReevaluateAt = now + 1
    -- Must Complete travel packages retain their destination even if a
    -- concurrent quest fragment makes a higher-priority Find eligible.
    if previous and previous.PackageType == travel and bit32.btest(previous.PackageFlags or 0, 4)
        and vm.Pages:Get('World', nil, 'OBPackages', actor.Id) ~= previous.RecordId then
        return previous
    end
    local selected
    for _, key in (actor.Record or actor.Object.Record).PackageIds or {} do
        local package = vm.Records:GetRecord(key)
        local target = package and package.TargetForm and vm:Resolve(package.TargetForm)
        if package and Packages.Scheduled(vm.Clock, package) and vm:Matches(package, actor, nil, nil, target) then
            selected = package
            break
        end
    end
    actor.Package = selected
    if actor.Object:GetAttribute('CurrentPackageId') ~= (selected and selected.RecordId) then
        actor.Object:SetAttribute('CurrentPackageId', selected and selected.RecordId)
    end
    if selected and (not previous or selected.RecordId ~= previous.RecordId) then
        actor.Origin = actor.Object.Position
        actor.Following = false
    end
    if previous and (not selected or selected.RecordId ~= previous.RecordId) then
        vm.Pages:Set('World', nil, 'OBPackages', actor.Id, nil)
        vm:Dispatch(actor, vm.Event.OnPackageChange, previous.RecordId)
    end
    return actor.Package
end

function Packages.IsGreeting(package)
    return package.PackageType == dialogue and package.TargetForm == 0x14
end

local function Range(value, fallback)
    return if value and value > 0 then value else fallback
end

local function Approach(actor, target, walk, delta, distance)
    if not target or not target.Object or target.Object.Parent ~= actor.Object.Parent then
        return false
    end
    return walk(actor.Object, target.Id, delta, target.Object.Position, distance, true)
end

local function Destination(vm, actor, package)
    if package.LocationType == nearReference then
        return vm:Position({Id = package.LocationId, Form = package.LocationForm})
    elseif package.LocationType == currentLocation then
        return actor.Origin
    elseif package.LocationType == editorLocation then
        return actor.Home
    end
end

local function Authorized(actor, door)
    if not door:GetAttribute('Locked') then
        return true
    end
    local ref = {Object = actor}
    local owner = door:GetAttribute('OwnerId')
    local key = door:GetAttribute('KeyId')

    return (owner and (actor.Record.RecordId == owner or Queries[73].Run(nil, ref, {Id = owner}) >= 0))
        or (key and Queries[47].Run(nil, ref, {Id = key}) > 0)
end

function Packages.OpenDoor(vm, actor, destination, Vector3)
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
    if not door.IsOpen and Authorized(actor, door) then
        local source = vm:Bind(tonumber(actor.Id))
        if door:GetAttribute('Teleport') then
            local cell = vm.World:GetObjectById('cell:' .. (door:GetAttribute('DestinationCellId') or ''))
            if cell ~= actor.Parent or not door:GetAttribute('DestinationX') then
                return
            end
            local point = Vector3.new(door:GetAttribute('DestinationX'), door:GetAttribute('DestinationY'),
                door:GetAttribute('DestinationZ'))
            if (point - destination).Magnitude >= direction.Magnitude then
                return
            end
            if vm:Interact(vm:Bind(tonumber(door.Id)), source, vm.Event.OnActivate)
                and vm.Simulation:RelocateActor(actor, point, cell, door:GetAttribute('DestinationYaw')) then
                return door, true
            end
        elseif vm:Interact(vm:Bind(tonumber(door.Id)), source, vm.Event.OnActivate) then
            door:SetAttribute('Locked', false, true)
            door:SetAttribute('LockLevel', 0, true)
            door.IsOpen = true
            return door
        end
    end
end

function Packages.Finish(vm, actor, package)
    if vm.Pages:Get('World', nil, 'OBPackages', actor.Id) ~= package.RecordId then
        vm.Pages:Set('World', nil, 'OBPackages', actor.Id, package.RecordId)
        vm:Dispatch(actor, vm.Event.OnPackageDone, package.RecordId)
        actor.ReevaluateAt = nil
    end
end

function Packages.Advance(vm, actor, package, walk, delta)
    if not package or vm.Pages:Get('World', nil, 'OBPackages', actor.Id) == package.RecordId then
        return
    end
    local kind = package.PackageType
    local target = package.TargetForm and vm:Resolve(package.TargetForm)
    if Packages.IsGreeting(package) then
        local player = vm.Player
        if vm:CanTalk(player, actor) and not player:GetAttribute('DialogueSpeaker')
            and Approach(actor, target, walk, delta, Range(package.TargetRadius, 100)) then
            vm.Simulation:TurnTowards(actor.Object, player.Position, delta, 90)
            vm.OnGreeting(actor, player, package)
        end
        return
    end

    local point = Destination(vm, actor, package)
    local radius = Range(package.LocationRadius, 46)
    local spacing = Range(package.TargetRadius, 128)
    if kind == find and target and target.Object:IsA('Actor') then
        if target.Object:GetAttribute('Dead') then
            Packages.Finish(vm, actor, package)
        elseif Combat.Hostile(vm, actor, target) then
            Combat.Start(vm, actor, target)
        elseif Approach(actor, target, walk, delta, spacing) then
            Packages.Finish(vm, actor, package)
        end
        return
    elseif kind == follow or kind == escort then
        if not target or not target.Object or target.Object.Parent ~= actor.Object.Parent then
            return
        end
        local separation = (actor.Object.Position - target.Object.Position).Magnitude
        if kind == follow then
            -- A follow location terminates the procedure. Until the leader
            -- reaches it, navigate to the live reference, never a future package.
            if not point or (point - target.Object.Position).Magnitude > radius + spacing then
                if separation > spacing + 12 or actor.Following then
                    actor.Following = not Approach(actor, target, walk, delta, spacing)
                end
                return
            end
        elseif separation > spacing + 48 then
            vm.Simulation:TurnTowards(actor.Object, target.Object.Position, delta, 90)
            return
        end
    elseif kind == activate then
        if not target or not target.Object or target.Object:GetAttribute('Disabled') then
            return
        end
        if not point then
            point, radius = target.Object.Position, 96
        end
    elseif kind ~= travel then
        vm:Warn('unsupported package type ' .. tostring(kind), package, actor)
        return
    end

    if not point or not walk(actor.Object, package.RecordId, delta, point, radius) then
        return
    end
    if vm:InExchange(actor) then
        return
    end
    if kind == activate then
        if not Approach(actor, target, walk, delta, 160) then
            return
        end
        vm:Interact(vm:Bind(target.Form), actor, vm.Event.OnActivate)
    end
    Packages.Finish(vm, actor, package)
end

-- One package per active actor, even when multiple listeners share a cell.
function Packages.Update(vm, players, walk, delta)
    local participants = players:GetPlayers()
    local previous = vm.Player
    for _, ref in vm.Active do
        local object = ref.Object
        if not object.IsValid then
            continue
        end
        if object:GetAttribute('Disabled') or object:GetAttribute('Dead')
            or object:GetAttribute('Unconscious') or object:GetAttribute('InCombat')
            or object:GetAttribute('KnockedDown') or not object.Record.PackageIds then
            continue
        end
        local nearest, distance = nil, math.huge
        for _, participant in participants do
            local player = participant.Actor
            if player.Parent == object.Parent and player:GetAttribute('CharacterName') then
                local range = (player.Position - object.Position).Magnitude
                if range < distance then
                    nearest, distance = player, range
                end
            end
        end
        if ref.Conversation and ref.Conversation.IsValid then
            continue
        end
        if nearest then
            vm.Player = nearest
            ref.Home = ref.Home or object.Position
            Packages.Advance(vm, ref, Packages.Select(vm, ref), walk, delta)
        end
    end
    vm.Player = previous
end

return Packages
