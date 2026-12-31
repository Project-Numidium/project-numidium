-- Shared by world preparation, authoritative simulation and client prediction.
local Session = {
    Skills = Skills,
    ActivationReach = 192,
    StartingCell = 'ImperialDungeon01',
}

function Session.Start(cell)
    assert(string.lower(cell) == string.lower(Session.StartingCell), 'No player start defined for ' .. cell)
    return 'oblivion.esm:0x7', 'CGPlayerStartMarker', {
        RequireExactContent = true,
        CheckpointOnShutdown = true,
        -- Admission grants refer to short-lived actors. Never transfer them to a new session.
        TransientAttributes = {
            'EscortActorId', 'TravelActorId', 'DialogueSpeaker', 'DialogueRevision',
            'DialogueInfo', 'DialogueChoices', 'DialogueHeard',
        },
    }
end

-- Feet-relative dimensions in world units. Limit the floor search to the marker's
-- immediate vicinity so a missing floor cannot spawn the player on another level.
local character = table.freeze({
    Radius = 24,
    Height = 128,
    EyeHeight = 112,
    SpawnLift = 16,
    SpawnDrop = 48,
    OccupiedSpawnRadius = 144,
    StepUp = 24,
    StepDown = 32,
    MaxSlope = 45,
    Gravity = 784,
    MaxFallSpeed = 4000,
    -- The edge of a slanted riser can hide the tread from a single walking step.
    ExtraSteps = true,
})

-- Legacy material layers that can yield to a walking actor. Fixed and
-- keyframed parts keep their authored motion even in a movable assembly.
local clutter, weapon, prop = 4, 5, 10
local dynamics = table.freeze({
    Layers = table.freeze({ clutter, weapon, prop }),
    Gravity = character.Gravity,
    Settle = true,
    ActorRadiusScale = 0.92,
    MaxPushSpeed = 240,
})

function Session.Dynamics()
    return dynamics
end

-- The renderer uses vertical degrees and world-unit clip distances.
local presentation = table.freeze({
    VerticalFieldOfView = 65,
    NearClip = 3,
    FarClip = 8192,
    NormalMapPattern = '_n',
})

local function CameraPose(yaw, pitch, previewYaw, thirdPerson)
    if previewYaw then
        -- Keep the off-center portrait facing the spawn direction, with the gate behind it.
        return character.EyeHeight, yaw + previewYaw, 0
    end

    if thirdPerson then
        return character.EyeHeight + 6, yaw, pitch, 148, 8
    end

    return character.EyeHeight, yaw, pitch
end

function Session.Presentation()
    return presentation, CameraPose
end

function Session.Movement(settings)
    -- The HUD also queries character dimensions before a world is available.
    if not settings then
        return character
    end
    local movementSpeed = MovementSpeed.Create(settings)
    local minimum = math.max(0, settings.fjumpheightmin or 64)
    local maximum = math.max(minimum, settings.fjumpheightmax or 164)
    local moveBase = settings.fjumpmovebase or 0
    local moveMult = settings.fjumpmovemult or 0.3

    local function Velocity(input, seconds, position, actor, grounded, onSlope, lateral, forward)
        local swimLevel = actor.WaterLevel and actor.WaterLevel - character.Height * 0.5
        local swimming = swimLevel and position.Z < swimLevel
        local speed = movementSpeed(actor, input.Run, input.Sneak, input.Stance == 'Weapon', swimming)
        local scale = speed / math.max(1, math.sqrt(input.Right ^ 2 + input.Forward ^ 2))
        local x, y = input.Right * scale, input.Forward * scale
        local jump = 0

        if swimming or (actor.Encumbrance or 0) > 1 then
            return x, y, 0, false, swimLevel, nil
        elseif grounded and input.Jump and not onSlope then
            local skill = math.clamp(Skills.GetLevel(actor, 'Acrobatics'), 0, 255)
            local height = minimum + (maximum - minimum) * skill / 100
            -- The character solver advances position before subtracting gravity.
            -- Offset the launch by half a step to keep the apex near the GMST height.
            jump = math.max(0, math.sqrt(2 * character.Gravity * height) - character.Gravity * seconds / 2)
        elseif not grounded and lateral ~= nil then
            -- Inertia already carries the launch velocity. Steer relative to it.
            local control = math.clamp(moveBase + moveMult, 0, 1)
            x = (x - lateral) * control
            y = (y - forward) * control
        end

        return x, y, jump, false, swimLevel, nil
    end

    return character, Velocity
end

local prisonSwitch = 'oblivion.esm:0x4e90d'
local prisonWall = 'oblivion.esm:0x1fc41'
local tunnelDoor = 'oblivion.esm:0x248b2'

function Session.Mechanisms()
    return {
        Door = {Sequence = 'Open', ReverseSequence = 'Close'},
        [prisonSwitch] = { Sequence = 'Forward', Seconds = 10, Linked = prisonWall },
        [prisonWall] = { Sequence = 'Forward', Seconds = 10 },
    }
end

local function DecideActivation(request)
    local target = request.Target

    if not target or not request.ActorId or request.ActorId == '' then
        return 'Reject'
    end

    local reference = target:GetAttribute('ReferenceId')

    if request.TargetType == 'NPC' then
        return if target:GetAttribute('InCombat') then 'Reject' else 'Handled'
    end

    if request.TargetType == 'Activator' then
        -- Only the escort operates this switch during character generation.
        -- No player or client script can grant the server's authorization.
        if reference == prisonSwitch and target:GetAttribute('EscortActorId') == request.ActorId then
            return 'Standard', 'Open'
        end

        if reference ~= prisonSwitch and target:GetAttribute('Scripted') then
            return 'Handled'
        end
        return 'Reject', 'Progression'
    end

    if request.TargetType ~= 'Door' then
        return 'Reject'
    end

    if target:GetAttribute('Locked') then
        return 'Reject', 'Locked'
    end

    if target:GetAttribute('Scripted') then
        if reference ~= tunnelDoor then
            return 'Handled'
        end
        if target:GetAttribute('TravelActorId') ~= request.ActorId then
            return 'Reject', 'Progression'
        end
    end

    if target:GetAttribute('Teleport') then
        return 'Standard', 'Travel'
    end

    return 'Standard', if target.IsOpen then 'Close' else 'Open'
end

function Session.Activation()
    return DecideActivation, 1, Session.ActivationReach
end

local monthLengths = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}

-- Oblivion.esm starts at 01:00 on the 27th of Last Seed, day index 238.
local timeScale = 30
local function GameHours(seconds)
    return 1 + seconds * timeScale / 3600
end

local function Date(seconds)
    local hours = GameHours(seconds)
    local days = math.floor(hours / 24)
    local date = 238 + days
    local day = date % 365
    local month = 1

    while day >= monthLengths[month] do
        day -= monthLengths[month]
        month += 1
    end

    return {
        Year = 433 + math.floor(date / 365), Month = month, Day = day + 1,
        Hour = hours % 24, DaysPassed = days + 1, TimeScale = timeScale, SimulationSeconds = seconds,
    }
end

function Session.Calendar(timeService, clock)
    function timeService:GetTime()
        return Date(clock:GetAttribute('Seconds') or 0)
    end
end

function Session.Simulation(clock, persistence, playerAdded)
    -- The world owns the passage and door states. Discovery belongs to each
    -- character in this world, even when another player opened the way.
    playerAdded:Connect(function(player)
        local actor = player.Actor
        local visited = persistence:Get('CharacterWorld', actor, 'Oblivion', 'VisitedCells') or {}

        local function Visit()
            local cell = actor.Parent

            if cell and not visited[cell.Id] then
                visited[cell.Id] = true
                persistence:Set('CharacterWorld', actor, 'Oblivion', 'VisitedCells', visited)
            end
        end

        Visit()
        actor:GetPropertyChangedSignal('Parent'):Connect(Visit)
    end)

    local seconds = clock:GetAttribute('Seconds') or 0

    local function PublishDate()
        local date = Date(seconds)

        for _, key in {'Year', 'Month', 'Day', 'DaysPassed', 'TimeScale'} do
            clock:SetAttribute(key, date[key], true)
        end
    end

    PublishDate()
    clock:SetAttribute('Hour', GameHours(seconds) % 24)
    return function(delta)
        local previous = seconds
        seconds += delta
        if math.floor(GameHours(seconds) / 24) ~= math.floor(GameHours(previous) / 24) then
            PublishDate()
        end

        clock:SetAttribute('Hour', GameHours(seconds) % 24)
        clock:SetAttribute('Seconds', seconds, true)
    end
end

return table.freeze(Session)
