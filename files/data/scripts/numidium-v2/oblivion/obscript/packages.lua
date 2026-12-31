-- Evaluate PKID in plugin priority order. Reuse the selected package until the
-- next evaluation so pathfinding and OnPackageDone have a stable identity.
local Packages = {}
local follow, travel, activate, dialogue = 1, 6, 8, 9

-- A follower can have an explicit stopping point in its next travel package.
-- Resolve this once when the package changes instead of scanning PKID every tick.
local function Rendezvous(vm, actor, quest)
    for _, key in actor.Record.PackageIds do
        local nextPackage = vm.Records:GetRecord(key)
        if nextPackage and nextPackage.LocationId and nextPackage.PackageType == travel then
            for _, condition in nextPackage.TES4Conditions or {} do
                if condition.FunctionId == 58 and condition.FormId == quest.Id and condition.Comparison == quest.Stage + 1 then
                    return nextPackage.LocationId
                end
            end
        end
    end
end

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

function Packages.Select(vm, actor, quest)
    local stage = if quest then quest.Stage else -1
    local now = vm.Clock:GetAttribute('Seconds') or 0
    if actor.PackageStage == stage and now < (actor.ReevaluateAt or 0) and actor.Listener == vm.Player then
        return actor.Package
    end
    actor.PackageStage = stage
    local previous = actor.Package
    actor.Listener = vm.Player
    actor.ReevaluateAt = now + 1
    local selected
    for _, key in (actor.Record or actor.Object.Record).PackageIds or {} do
        local package = vm.Records:GetRecord(key)
        local target = package and package.TargetForm and vm:Resolve(package.TargetForm)
        if package and Packages.Scheduled(vm.Clock, package) and vm:Matches(package, actor, nil, nil, target) then
            selected = package
            actor.Rendezvous = if quest and package.PackageType == follow then Rendezvous(vm, actor, quest) else nil
            break
        end
    end
    actor.Package = selected
    if previous and (not selected or selected.RecordId ~= previous.RecordId) then
        vm.Pages:Set('World', nil, 'OBPackages', actor.Id, nil)
        vm:Dispatch(actor, vm.Event.OnPackageChange, previous.RecordId)
    end
    return actor.Package
end

function Packages.IsGreeting(package)
    return package.PackageType == dialogue and package.TargetForm == 0x14
end

function Packages.Advance(vm, actor, package, walk, delta)
    if not package then
        return false
    end
    if vm.Pages:Get('World', nil, 'OBPackages', actor.Id) == package.RecordId then
        return true
    end

    if Packages.IsGreeting(package) then
        local player = vm.Player
        if not vm:CanTalk(player, actor) or player:GetAttribute('DialogueSpeaker') then
            return false
        end

        local radius = if package.TargetRadius and package.TargetRadius > 0 then package.TargetRadius else 100
        if walk(actor.Object, player.Id, delta, player.Position, radius) then
            vm.Simulation:TurnTowards(actor.Object, player.Position, delta, 90)
            return vm.OnGreeting(actor, player, package)
        end
        return false
    end

    if package.PackageType ~= travel and package.PackageType ~= follow and package.PackageType ~= activate then
        vm:Warn('unsupported package type ' .. tostring(package.PackageType), package, actor)
        return false
    end
    local marker = package.LocationId or actor.Rendezvous
    local arrived
    if package.LocationForm == 0x14 then
        arrived = walk(actor.Object, marker, delta, vm.Player.Position, package.LocationRadius)
    elseif marker then
        arrived = walk(actor.Object, marker, delta)
    elseif package.PackageType == follow and package.TargetForm then
        local leader = vm:Resolve(package.TargetForm)
        if leader then
            walk(actor.Object, leader.Id, delta, leader.Object.Position, package.TargetRadius)
        end
        return false
    end

    if arrived and not (vm.DeferCompletion and vm.DeferCompletion(actor, package)) then
        if package.PackageType == activate and package.TargetForm then
            local target = vm:Bind(package.TargetForm)
            if not target then
                return false
            end
            vm.Action = actor.Form
            vm:Dispatch(target, vm.Event.OnActivate)
            vm.Action = nil
        end
        vm.Pages:Set('World', nil, 'OBPackages', actor.Id, package.RecordId)
        vm:Dispatch(actor, vm.Event.OnPackageDone, package.RecordId)
    end
    return arrived
end

-- Evaluate each active placement once, even when several players share a
-- cell. An encounter can take ownership of advancing its own cast.
function Packages.Update(vm, players, walk, delta, managed)
    local participants = players:GetPlayers()
    local now = vm.Clock:GetAttribute('Seconds') or 0
    if now >= (vm.NextScan or 0) then
        vm.NextScan = now + 1
        vm.Active = {}
        local visited = {}
        for _, participant in participants do
            local player = participant.Actor
            local cell = player.Parent
            if not cell or visited[cell.Id] or not player:GetAttribute('CharacterName') then
                continue
            end
            visited[cell.Id] = true
            for _, object in cell:GetChildren() do
                local form = tonumber(object.Id)
                if form and object:IsA('Actor') and object.Record then
                    local ref = vm:Resolve(form)
                    if ref then
                        vm:ObserveActor(ref)
                        table.insert(vm.Active, ref)
                    end
                end
            end
        end
    end
    local previous = vm.Player
    for _, ref in vm.Active do
        local object = ref.Object
        if not object.IsValid then
            continue
        end
        if managed[ref.Form] or object:GetAttribute('Disabled') or object:GetAttribute('Dead')
            or object:GetAttribute('InCombat') or not object.Record.PackageIds then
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
        if nearest then
            vm.Player = nearest
            local package = Packages.Select(vm, ref)
            if package then
                if package.PackageType == travel or package.PackageType == follow or package.PackageType == activate
                    or Packages.IsGreeting(package) then
                    vm:Bind(ref.Form)
                end
                Packages.Advance(vm, ref, package, walk, delta)
            end
        end
    end
    vm.Player = previous
end

return Packages
