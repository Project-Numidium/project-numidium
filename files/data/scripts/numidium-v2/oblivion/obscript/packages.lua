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

function Packages.Select(vm, actor, quest)
    local stage = quest.Stage
    if actor.PackageStage == stage then
        return actor.Package
    end
    actor.PackageStage = stage
    local previous = actor.Package
    actor.Package = nil
    for _, key in actor.Record.PackageIds or {} do
        local package = vm.Records:GetRecord(key)
        if package and vm:Matches(package, actor) then
            actor.Package = package
            actor.Rendezvous = if package.PackageType == follow then Rendezvous(vm, actor, quest) else nil
            break
        end
    end
    if actor.Package ~= previous and previous then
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

return Packages
