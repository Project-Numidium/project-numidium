local SimulationService, Advance, clock, native, Vector3, UpdateWeather, Dialogue = ...
local ActorService = {}
local AnimationService = native.Services.AnimationService
local ActorMovementService = native.Services.ActorMovementService
local agents = setmetatable({}, {__mode = 'k'})
local packages = {Idle = true, Wander = true, Travel = true, Follow = true, Escort = true}
local settings = native.Settings
local voiceEvent = native.ReplicationService:CreateEvent('Numidium.Voice')
local soundEvent = native.ReplicationService:CreateEvent('Numidium.Sound3D')
local simulationSeconds = clock:GetAttribute('Seconds') or 0
local nextThink = 0

local function Distance(a, b)
    return (a - b).Magnitude
end

function native.AnimationPath(actor, stats)
    if actor:IsA('Creature') then
        local model = if stats.Model ~= '' then stats.Model else actor.Record and actor.Record.Model
        local path = string.lower(model or ''):gsub('\\', '/'):gsub('^meshes/', '')
        local directory, file = path:match('^(.-)([^/]+)%.nif$')

        if file then
            return 'meshes/' .. directory .. 'x' .. file .. '.kf'
        end
    end

    return 'meshes/xbase_anim.kf'
end

local function ClipSpeed(path, group)
    local keys = AnimationService:GetAnimationKeys(path, group)
    local start = keys['loop start'] or keys.start
    local stop = keys['loop stop'] or keys.stop

    if not start or not stop or stop <= start then
        return 0
    end

    local speed = AnimationService:GetAnimationVelocity(path, 'bip01', start, stop)

    if speed == 0 then
        speed = AnimationService:GetAnimationVelocity(path, 'root bone', start, stop)
    end

    return speed
end

local function GetWalkSpeed(actor, agent)
    if not agent.BaseSpeed then
        local stats = native.Stats(actor)
        agent.BaseSpeed = stats.Speed or stats.speed or 40
        agent.BaseStrength = stats.Strength or stats.strength or 40
        agent.BaseAthletics = stats.Athletics or 0
        agent.BaseWeight = stats.BaseInventoryWeight or 0
        agent.RaceWeight = stats.RaceWeight or 1

        if actor:IsA('Creature') and not actor:GetAttribute('Flying') then
            local path = native.AnimationPath(actor, stats)
            agent.WalkVelocity = ClipSpeed(path, 'walkforward')
            agent.RunVelocity = ClipSpeed(path, 'runforward')
        end
    end

    local speed = actor:GetAttribute('Speed') or agent.BaseSpeed

    if actor:IsA('Creature') then
        local minimum = settings.fminwalkspeedcreature or 5
        local maximum = settings.fmaxwalkspeedcreature or 300

        return math.max(0, minimum + (maximum - minimum) * speed / 100)
    end

    local load = actor:GetAttribute('Encumbrance')

    if not load or (actor.Inventory and not actor.Inventory.IsResolved) then
        local strength = actor:GetAttribute('Strength') or agent.BaseStrength
        local capacity = strength * (settings.fencumbrancestrmult or 5)
        local weight = agent.BaseWeight + (actor:GetAttribute('Burden') or 0) - (actor:GetAttribute('Feather') or 0)

        load = math.max(0, weight) / math.max(1, capacity)
    end

    if load > 1 then
        return 0
    end

    local minimum = settings.fminwalkspeed or 100
    local maximum = settings.fmaxwalkspeed or 200
    local weight = 1 - (settings.fencumberedmoveeffect or 0) * load

    return math.max(0, (minimum + (maximum - minimum) * speed / 100) * weight)
end

local function GetAgent(actor)
    local agent = agents[actor]

    if not agent or agent.Cell ~= actor.Parent.Id then
        local travel = native.Load(actor, 'ReturnTravel')
        local destination = nil

        if travel.Cell == actor.Parent.Id then
            destination = Vector3.new(travel.X, travel.Y, travel.Z)
        elseif travel.Cell then
            native.Save(actor, 'ReturnTravel', nil, true)
        end

        agent = {Cell = actor.Parent.Id, Home = destination or actor.Position, ReturnTo = destination}
        agents[actor] = agent
    end

    return agent
end

local function SetLocomotion(actor, moving, running)
    local gait = if running then 'runforward' else 'walkforward'

    actor:SetAttribute('Running', running and moving == true, true)
    actor:SetAttribute('Locomotion', if moving then gait else 'idle', true)
end

function native.StopMoving(actor)
    if actor.ClassName ~= 'Actor' then
        SetLocomotion(actor, false, false)
    end
end

local function GetMovementSpeed(actor, running)
    local agent = GetAgent(actor)
    local walk = GetWalkSpeed(actor, agent)
    local scale = (actor:GetAttribute('Scale') or 1) * agent.RaceWeight
    local speed = walk * scale

    -- Ground creatures play both clips at a rate derived from the walk cycle.
    -- The run cycle covers a different distance at that same playback rate.
    if agent.RunVelocity and agent.RunVelocity > 1 and walk > 0 then
        local rate = if agent.WalkVelocity > 1 then walk / agent.WalkVelocity else 1
        speed = agent.RunVelocity * rate * scale
    elseif actor:IsA('NPC') then
        local athletics = actor:GetAttribute('Athletics') or agent.BaseAthletics
        speed *= (settings.fbaserunmultiplier or 1.75) + athletics * 0.01 * (settings.fathleticsrunbonus or 1)
    end

    return if running then speed else walk * scale, walk, scale, speed
end

function native.FaceTarget(actor, target, delta)
    local speed = GetMovementSpeed(actor, true)

    return ActorMovementService:TurnTowards(actor, target.Position, delta, speed)
end

-- Limits on the change in normalized movement per second, as in the original NPC controller.
local acceleration = 3
local turning = 6

local function MoveTo(actor, destination, delta, running, wander)
    local speed, walk, scale, maxSpeed = GetMovementSpeed(actor, running)

    local moving = speed > 0 and native.Move(actor, destination, delta, speed, wander, maxSpeed, acceleration, turning)

    actor:SetAttribute('StrideScale', scale, true)
    actor:SetAttribute('WalkSpeed', walk * scale, true)
    SetLocomotion(actor, moving, running)
end

function native.Strafe(actor, right, forward, delta)
    local speed, walk, scale = GetMovementSpeed(actor, true)
    local velocity = Vector3.new(right, forward, 0) * speed
    local moved = ActorMovementService:MoveRelative(actor, velocity, delta)

    actor:SetAttribute('StrideScale', scale, true)
    actor:SetAttribute('WalkSpeed', walk * scale, true)
    SetLocomotion(actor, moved == true, true)
end

function native.RunTo(actor, destination, delta)
    MoveTo(actor, destination, delta, true, false)
end

-- Like AiInternalTravel, preserve one return trip across pursuit, combat and
-- changes of opponent. Travel, escort and follow already have their own goals.
function native.InterruptPackage(actor)
    if actor.ClassName == 'Actor' or actor:GetAttribute('InCombat') then
        return
    end

    local agent = GetAgent(actor)
    local packageName = actor:GetAttribute('Package') or 'Idle'

    if not agent.ReturnTo and (packageName == 'Wander' or packageName == 'Idle') then
        local destination = agent.Goal or actor.Position
        agent.ReturnTo = destination
        native.Save(actor, 'ReturnTravel', {
            Cell = actor.Parent.Id,
            X = destination.X,
            Y = destination.Y,
            Z = destination.Z,
        }, true)
    end

    agent.Goal = nil
    agent.NearPostSince = nil
    native.StopMoving(actor)
end

function native.IsReturning(actor)
    local agent = agents[actor]
    return agent and agent.ReturnTo ~= nil
end

local function SetGoal(actor, position)
    for _, axis in {'X', 'Y', 'Z'} do
        actor:SetAttribute('Goal' .. axis, if position then position[axis] else nil)
    end
end

local function GetGoal(actor)
    local x = actor:GetAttribute('GoalX')

    if x then
        return Vector3.new(x, actor:GetAttribute('GoalY'), actor:GetAttribute('GoalZ'))
    end

    return nil
end

function ActorService:GetActiveObjects()
    return native.Active()
end

-- Morrowind places actor references above the floor. Use the same waterline as actor movement.
local function GetPlacementTrace(actor, _, swimLevel)
    if actor:GetAttribute('Flying') or actor:GetAttribute('CollisionDisabled') then
        return nil
    end

    if swimLevel and actor.Position.Z < swimLevel then
        return nil
    end

    local lift = 20
    local traceDepth = 8192
    local maxFloorDifference = 35

    return lift, traceDepth, maxFloorDifference
end

function ActorService:Spawn(cell, recordId, position, settleOnGround)
    return native.Spawn(cell, recordId, position, settleOnGround ~= false)
end

function ActorService:Destroy(object)
    native.Destroy(object)
end

function ActorService:SetPackage(actor, packageName, target, destination, radius)
    assert(packages[packageName] and (actor:IsA('NPC') or actor:IsA('Creature')), 'Invalid AI package')
    assert((packageName ~= 'Follow' and packageName ~= 'Escort') or target, 'Expected a target')
    assert((packageName ~= 'Travel' and packageName ~= 'Escort') or destination, 'Expected a destination')

    actor:SetAttribute('Package', packageName, true)
    actor:SetAttribute('Target', if target then native.Identity(target) else nil)
    actor:SetAttribute('Radius', radius or 0)
    SetGoal(actor, destination)
    native.Save(actor, 'ReturnTravel', nil, true)
    agents[actor] = nil
end

function ActorService:LookAt(actor, target)
    assert(actor:IsA('Actor') and (not target or target:IsA('Actor')))
    actor:SetAttribute('LookTarget', if target then target.Id else nil, true)
end

-- Public, positional speech. Private MWScript dialogue travels with the listener's prompt instead.
function ActorService:PlayVoice(actor, path)
    assert(actor:IsA('Actor'))
    assert(type(path) == 'string' and #path > 0 and #path <= 256)
    assert(not path:find('..', 1, true) and not path:find(':', 1, true))

    voiceEvent:FireAllClients(actor, path)
end

function native.Say(speaker, listener, topic, recipient)
    local path, subtitle = native.Voice(speaker, listener, topic, math.random(0, 99))

    if not path then
        return false
    end

    -- A replicated string is limited to 512 bytes. Reassemble before displaying UTF-8.
    local parts = {subtitle:sub(1, 512)}

    for start = 513, #subtitle, 512 do
        table.insert(parts, subtitle:sub(start, start + 511))
    end

    if recipient then
        voiceEvent:FireClient(recipient, speaker, path, table.unpack(parts))
    else
        voiceEvent:FireAllClients(speaker, path, table.unpack(parts))
    end

    return true
end

function ActorService:PlaySound3D(source, soundId, volume, pitch)
    assert(source:IsA('WorldObject'))
    assert(type(soundId) == 'string' and #soundId > 0 and #soundId <= 512)

    -- Passing the object limits delivery to clients that receive this source.
    soundEvent:FireAllClients(source, soundId, volume or 1, pitch or 1)
end

local function OnActivationRejected(target, reason)
    if reason ~= 'Locked' then
        return
    end

    if target:IsA('Door') then
        ActorService:PlaySound3D(target, 'LockedDoor')
    elseif target:IsA('Container') then
        ActorService:PlaySound3D(target, 'LockedChest')
    end
end

native.ActivationRejected:Connect(OnActivationRejected)

function ActorService:PlayAnimation(actor, name, duration, marker, priority)
    assert(actor:IsA('Actor') and type(name) == 'string' and #name > 0 and #name <= 64)
    assert(duration > 0 and duration <= 3600 and (not marker or (marker >= 0 and marker <= duration)))

    priority = priority or 0

    if (actor:GetAttribute('AnimationPriority') or -math.huge) > priority then
        return false
    end

    actor:SetAttribute('AnimationPriority', priority)
    actor:SetAttribute('Animation', name, true)
    actor:SetAttribute('AnimationStart', simulationSeconds, true)
    actor:SetAttribute('AnimationEnd', simulationSeconds + duration, true)
    actor:SetAttribute('Marker', if marker then simulationSeconds + marker else nil)

    return true
end

local function UpdateAnimation(actor)
    local marker = actor:GetAttribute('Marker')
    local finish = actor:GetAttribute('AnimationEnd')

    if marker and marker <= simulationSeconds then
        actor:SetAttribute('Marker', nil)
        native.Mark(actor.Id)
    end

    if finish and finish <= simulationSeconds then
        if actor:GetAttribute('CastSpell') then
            actor:SetAttribute('CastSpell', nil, true)
            actor:SetAttribute('CastFizzle', nil, true)
            actor:SetAttribute('CastRange', nil, true)
        end

        actor:SetAttribute('AnimationPriority', nil)
        actor:SetAttribute('AnimationEnd', nil, true)
        actor:SetAttribute('Animation', nil, true)
    end
end

local function UpdateLifetime(object, elapsed)
    if not object:GetAttribute('Dead') and not object:IsA('Container') then
        return false
    end

    local since = object:GetAttribute('InactiveSince')

    if not since then
        object:SetAttribute('InactiveSince', elapsed)
        return true
    end

    if object:GetAttribute('Respawns') and elapsed - since >= 72 * 3600 then
        native.Reset(object)
        object:SetAttribute('InactiveSince', nil)
        object:SetAttribute('Disabled', nil, true)
        object:SetAttribute('Dead', false, true)
    elseif object:GetAttribute('Dead') and elapsed - since >= 72 * 3600 then
        object:SetAttribute('Disabled', true, true)
    end

    return true
end

local function FindTarget(actor, objects)
    local wanted = actor:GetAttribute('Target')
    local closest = nil
    local distance = math.huge

    for _, other in objects do
        if other ~= actor and other.Parent == actor.Parent and other:IsA('Actor') and native.CanInteract(actor, other)
            and not other:GetAttribute('Dead') and not other:GetAttribute('Disabled') then
            local record = other.Record
            local matches = wanted == native.Identity(other) or (record and string.lower(record.RecordId) == string.lower(wanted or ''))

            if matches or (wanted == 'player' and other.ClassName == 'Actor') then
                local separation = Distance(actor.Position, other.Position)

                if separation < distance then
                    distance = separation
                    closest = other
                end
            end
        end
    end

    return closest, distance
end

local function ChooseDestination(actor, agent, objects)
    local packageName = actor:GetAttribute('Package')

    if packageName == 'Follow' or packageName == 'Escort' then
        local target, distance = FindTarget(actor, objects)

        if not target then
            return nil
        end

        if packageName == 'Escort' then
            -- Start walking again only once the follower has caught up.
            local limit = if agent.Waiting then 310 else 510
            agent.Waiting = distance > limit

            if agent.Waiting then
                return nil
            end
        end

        if packageName == 'Follow' then
            return if distance > 96 then target.Position else nil
        end
    elseif packageName == 'Wander' then
        local radius = actor:GetAttribute('Radius') or 0

        if radius < 16 then
            return nil
        end

        if not agent.Destination or simulationSeconds >= agent.NextWander then
            agent.Destination = native.WanderPoint(actor, agent.Home, radius, math.random())

            if not agent.Destination then
                local angle = math.random() * 2 * math.pi
                local length = math.random() * radius

                agent.Destination = agent.Home + Vector3.new(math.sin(angle) * length, math.cos(angle) * length, 0)
            end

            agent.NextWander = simulationSeconds + math.random(5, 15)
        end

        return agent.Destination
    elseif packageName ~= 'Travel' then
        return nil
    end

    return GetGoal(actor)
end

local function OpenNearbyDoor(actor, destination, objects)
    local start = actor.Position
    local length = Distance(start, destination)

    for _, door in objects do
        if door:IsA('Door') and door.Parent == actor.Parent and not door.IsOpen
            and not door:GetAttribute('Locked') and not door:GetAttribute('Trapped')
            and not door:GetAttribute('Teleport') and not door:GetAttribute('Scripted')
            and native.CanInteract(actor, door) then
            local distance = Distance(start, door.Position)

            if distance < 100 and distance + Distance(door.Position, destination) < length + 24 then
                door.IsOpen = true
                return
            end
        end
    end
end

-- TES3 goals may sit above the floor, but reaching another deck doesn't count.
local function HasArrived(offset)
    return math.abs(offset.Z) <= 72 and offset.X^2 + offset.Y^2 <= 32^2
end

local function GetReturnDestination(actor, agent)
    if not agent.ReturnTo then
        return nil
    end

    local offset = agent.ReturnTo - actor.Position
    local distance = math.sqrt(offset.X^2 + offset.Y^2)
    local close = distance <= 64 + (actor.CollisionHeight or 0) / 2

    if not close then
        agent.NearPostSince = nil
    elseif not agent.NearPostSince then
        agent.NearPostSince = simulationSeconds
    end

    -- Allow a blocked post to finish after two seconds nearby, as in AiTravel.
    local blocked = agent.NearPostSince and simulationSeconds - agent.NearPostSince >= 2

    if HasArrived(offset) or blocked or offset.Magnitude > 7168 then
        agent.ReturnTo = nil
        agent.NearPostSince = nil
        native.Save(actor, 'ReturnTravel', nil, true)
    end

    return agent.ReturnTo
end

local function Think(actor, objects)
    local agent = GetAgent(actor)
    local destination = GetReturnDestination(actor, agent) or ChooseDestination(actor, agent, objects)
    agent.Goal = nil

    if destination and not HasArrived(destination - actor.Position) then
        if agent.ReturnTo or actor:GetAttribute('Package') ~= 'Wander' then
            OpenNearbyDoor(actor, destination, objects)
        end

        agent.Goal = destination
    elseif destination and (actor:GetAttribute('Package') == 'Travel' or actor:GetAttribute('Package') == 'Escort') then
        actor:SetAttribute('Package', 'Idle', true)
    end

    if not agent.Goal then
        native.StopMoving(actor)
    end
end

local function RollCreature(list, level, depth)
    if depth > 8 then
        return nil
    end

    local entries, chanceNone, allLevels = native.Leveled(list)
    local eligible = {}
    local highest = 0

    if not entries or math.random(100) <= chanceNone then
        return nil
    end

    for _, entry in entries do
        if entry.Level <= level and (allLevels or entry.Level >= highest) then
            if not allLevels and entry.Level > highest then
                highest = entry.Level
                table.clear(eligible)
            end

            table.insert(eligible, entry)
        end
    end

    if #eligible == 0 then
        return nil
    end

    local selected = eligible[math.random(#eligible)]

    if selected.Creature then
        return selected.Id
    end

    return RollCreature(selected.Id, level, depth + 1)
end

native.RollCreature = RollCreature

local function IndexSpawnCandidates(objects)
    local byId = {}
    local players = {}

    for _, object in objects do
        byId[object.Id] = object

        if object.ClassName == 'Actor' then
            table.insert(players, object)
        end
    end

    return byId, players
end

local function UpdateSpawn(point, byId, players, elapsed)
    local previous = byId[point:GetAttribute('Spawned')]

    if previous and previous.IsValid then
        if not previous:GetAttribute('Disabled') then
            return
        end

        native.Destroy(previous)
    end

    if elapsed < (point:GetAttribute('NextSpawn') or 0) then
        return
    end

    local level = 0

    for _, actor in players do
        if actor.Parent == point.Parent and native.CanInteract(actor, point) then
            level = math.max(level, actor:GetAttribute('Level') or 1)
        end
    end

    if level == 0 then
        return
    end

    local creature = RollCreature(point.Record.RecordId, level, 1)
    point:SetAttribute('NextSpawn', elapsed + 72 * 3600)

    if creature then
        local actor = ActorService:Spawn(point.Parent, creature, point.Position)
        point:SetAttribute('Spawned', actor.Id)
    end
end

-- Use the same passenger list when quoting a fare and crossing a cell boundary.
function native.GetTravelFollowers(leader, origin, position)
    local identity = native.Identity(leader)
    local followers = {}

    for _, actor in origin:GetChildren() do
        if actor:GetAttribute('Package') ~= 'Follow' or actor:GetAttribute('Dead')
            or actor:GetAttribute('Disabled') then
            continue
        end

        local target = actor:GetAttribute('Target')

        if (target == identity or target == 'player') and native.CanInteract(actor, leader)
            and Distance(actor.Position, position) <= 800 then
            table.insert(followers, actor)
        end
    end

    return followers
end

local function TransferFollowers()
    for _, crossing in native.Crossings() do
        for _, actor in native.GetTravelFollowers(crossing.Leader, crossing.Origin, crossing.Position) do
            native.Follow(actor, crossing.Leader)
            agents[actor] = nil
        end
    end
end

local function AdvancePackage(actor)
    if actor:GetAttribute('InCombat') or actor:GetAttribute('KnockedDown') or (actor:GetAttribute('Paralyze') or 0) > 0 then
        return
    end

    local agent = GetAgent(actor)
    local packageName = actor:GetAttribute('Package')
    local destination = agent.ReturnTo

    if not destination and packageName == 'Travel' then
        destination = GetGoal(actor)
    elseif not destination and packageName == 'Wander' then
        local radius = actor:GetAttribute('Radius') or 0

        if radius > 0 then
            destination = native.WanderPoint(actor, agent.Home, radius, math.random())
        end
    end

    if destination and Distance(destination, actor.Position) <= 7168 and SimulationService:RelocateActor(actor, destination) then
        if agent.ReturnTo then
            native.Save(actor, 'ReturnTravel', nil, true)
            agent.ReturnTo = nil
        elseif packageName == 'Travel' then
            actor:SetAttribute('Package', 'Idle', true)
        end

        agent.Goal = nil
        agent.Destination = nil
        native.StopMoving(actor)
    end
end

function native.FastForward(objects)
    local elapsed = clock:GetAttribute('Elapsed')
    local UpdateCellWeather = UpdateWeather(simulationSeconds, elapsed)

    for _, object in objects do
        if not object.IsValid then
            continue
        end

        if object:IsA('Cell') then
            UpdateCellWeather(object)
        elseif object:IsA('Actor') or object:IsA('Container') then
            if UpdateLifetime(object, elapsed) or object:GetAttribute('Disabled') then
                continue
            end

            -- Re-evaluate packages on waking instead of integrating a very large movement step.
            if object.ClassName ~= 'Actor' and object:IsA('Actor') and not object:GetAttribute('Dead') then
                AdvancePackage(object)
            end
        end
    end

    nextThink = simulationSeconds
end

local function OnStep(delta)
    Dialogue.Journal.Step()
    local seconds, elapsed = Advance(delta, native.Occupied())

    if not seconds then
        return
    end

    simulationSeconds = seconds
    TransferFollowers()

    local objects = native.Active()
    local UpdateCellWeather = UpdateWeather(seconds, elapsed)
    local think = seconds >= nextThink
    local byId, players

    if think then
        nextThink = seconds + 0.25
        byId, players = IndexSpawnCandidates(objects)
    end

    for _, object in objects do
        if not object.IsValid then
            continue
        end

        if think and object:GetAttribute('SpawnList') then
            UpdateSpawn(object, byId, players, elapsed)
        elseif object:IsA('Cell') then
            UpdateCellWeather(object)
        elseif object:IsA('Actor') or object:IsA('Container') then
            UpdateAnimation(object)

            if UpdateLifetime(object, elapsed) or object:GetAttribute('Disabled') then
                continue
            end

            if object.ClassName == 'Actor' or object:GetAttribute('InCombat') or object:GetAttribute('Pursuing') then
                continue
            end

            if object:GetAttribute('ConversationTarget') or object:GetAttribute('Greeting') or object:GetAttribute('Stagger')
                or (object:GetAttribute('Paralyze') or 0) > 0 then
                native.StopMoving(object)
                continue
            end

            local agent = agents[object]

            if think or not agent then
                Think(object, objects)
                agent = agents[object]
            end

            if agent and agent.Goal then
                local wander = not agent.ReturnTo and object:GetAttribute('Package') == 'Wander'
                MoveTo(object, agent.Goal, delta, false, wander)
            end
        end
    end
end

-- Keep old add-ons working while first-party scripts use the scoped service.
for name, method in ActorService do
    SimulationService[name] = method
end
native.ActorService = ActorService

return OnStep, GetPlacementTrace, ActorService
