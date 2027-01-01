-- Server-owned TES4 combat transitions. Script filters receive the acting
-- reference, including the player FormID for player-attributed events.
local Combat = {}

function Combat.Initialize(vm, actor)
    local object = actor.Object
    local record = object.Record
    local override = vm.Pages:Get('World', nil, 'OBEssential', record.RecordId)

    object:SetAttribute('Essential', if override == nil then record.Essential else override, true)
    if not object:GetAttribute('Health') and not object:GetAttribute('Dead') then
        local health = math.max(1, record.BaseHealth or 1)
        object:SetAttribute('MaxHealth', health, true)
        object:SetAttribute('Health', health, true)
    end
end

function Combat.SetEssential(vm, id, enabled)
    vm.Pages:Set('World', nil, 'OBEssential', id, enabled)
    for _, actor in vm.Active do
        if actor.Object.Record.RecordId == id then
            actor.Object:SetAttribute('Essential', enabled, true)
        end
    end
end

function Combat.SetReaction(vm, faction, other, value)
    vm.Pages:Set('World', nil, 'OBReaction', faction .. '/' .. other, value)
end

-- A find package can seek a non-hostile actor. Only pursue it as an
-- enemy when the active faction relationship calls for an attack.
function Combat.Hostile(vm, actor, target)
    for _, faction in actor.Object.Record.Factions or {} do
        for _, other in target.Object.Record.Factions or {} do
            local key = faction.Id .. '/' .. other.Id
            local reaction = vm.Pages:Get('World', nil, 'OBReaction', key)

            if reaction and reaction + 100 <= (actor.Object:GetAttribute('Aggression') or 0) then
                return true
            end
        end
    end
    return false
end

local function Filter(vm, actor)
    if actor then
        return if actor.Form == 0x14 then vm.PlayerId else actor.Id
    end
    return nil
end

function Combat.Stop(actor)
    local object = actor.Object
    object:SetAttribute('InCombat', nil, true)
    object:SetAttribute('CombatTarget', nil, true)
    actor.ReevaluateAt = nil
    actor.Cooldown = nil
    actor.Victim = nil
end

function Combat.Start(vm, actor, target)
    local object = actor.Object
    if not target or target.Object == object or object:GetAttribute('Dead') or target.Object:GetAttribute('Dead')
        or object.Parent ~= target.Object.Parent or object:GetAttribute('CombatTarget') == target.Form then
        return
    end
    object:SetAttribute('InCombat', true, true)
    object:SetAttribute('CombatTarget', target.Form, true)
    actor.Cooldown = 0.45
    actor.Victim = target.Object
    vm:Dispatch(actor, vm.Event.OnStartCombat, Filter(vm, target))
end

function Combat.Kill(vm, actor, killer)
    local object = actor.Object
    if object:GetAttribute('Dead') then
        return
    end
    Combat.Stop(actor)
    if object:GetAttribute('Essential') then
        object:SetAttribute('Health', 1, true)
        object:SetAttribute('KnockedDown', true, true)
        object:SetAttribute('RecoverAt', vm.Clock:GetAttribute('Seconds') + 5, true)
        return
    end
    object:SetAttribute('Health', 0, true)
    object:SetAttribute('Dead', true, true)
    vm:Dispatch(actor, vm.Event.OnDeath, Filter(vm, killer))
end

local function Strike(vm, actor, target, weapon)
    local victim = target.Object
    if victim:GetAttribute('Ghost') then
        return
    end
    local damage = math.max(1, weapon and weapon.BaseDamage or 1)
    local health = victim:GetAttribute('Health') or 1
    victim:SetAttribute('Health', math.max(0, health - damage), true)
    vm:Dispatch(target, vm.Event.OnHit, Filter(vm, actor))
    if victim:GetAttribute('Dead') then
        return
    end
    if victim:GetAttribute('Health') <= 0 then
        Combat.Kill(vm, target, actor)
    elseif target.Form ~= 0x14 and not victim:GetAttribute('InCombat') then
        Combat.Start(vm, target, actor)
    end
end

local function Pursue(vm, actor, walk, delta)
    local object = actor.Object
    local target = vm:Resolve(object:GetAttribute('CombatTarget'))
    if not target or (actor.Victim and actor.Victim ~= target.Object) or target.Object.Parent ~= object.Parent or target.Object:GetAttribute('Dead')
        or target.Object:GetAttribute('Disabled') or target.Object:GetAttribute('KnockedDown') then
        Combat.Stop(actor)
        return
    end
    local weapon = object.Equipment and object.Equipment:GetRecord('CarriedRight')
    local reach = 96 * math.max(0.6, weapon and weapon.Reach or 1)
    actor.Cooldown = math.max(0, (actor.Cooldown or 0) - delta)
    if walk(object, target.Id, delta, target.Object.Position, reach, true) then
        vm.Simulation:TurnTowards(object, target.Object.Position, delta, 180)
        if actor.Cooldown <= 0 then
            local height = vm.Vector3.new(0, 0, 64)
            local hit = object.Parent.Physics:Raycast(object.Position + height, target.Object.Position + height)
            if hit then
                return
            end
            actor.Cooldown = 1 / math.max(0.1, weapon and weapon.AttackSpeed or 1)
            Strike(vm, actor, target, weapon)
        end
    end
end

function Combat.Update(vm, walk, delta)
    local now = vm.Clock:GetAttribute('Seconds')
    for _, actor in vm.Active do
        local object = actor.Object
        if not object.IsValid or object:GetAttribute('Disabled') or object:GetAttribute('Dead') then
            continue
        end
        -- Fall damage and script commands can also exhaust an actor's health.
        if (object:GetAttribute('Health') or 1) <= 0 then
            Combat.Kill(vm, actor)
            continue
        end
        local recover = object:GetAttribute('RecoverAt')
        if recover and now >= recover then
            object:SetAttribute('KnockedDown', nil, true)
            object:SetAttribute('RecoverAt', nil, true)
            object:SetAttribute('Health', object:GetAttribute('MaxHealth'), true)
        elseif object:GetAttribute('CombatTarget') and not object:GetAttribute('Unconscious') then
            Pursue(vm, actor, walk, delta)
        end
    end
end

return Combat
