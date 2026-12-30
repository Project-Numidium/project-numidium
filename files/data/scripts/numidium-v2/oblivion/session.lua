-- Shared by world preparation, authoritative simulation and client prediction.
local Session = {
    ActivationReach = 192,
    StartingCell = 'ImperialDungeon01',
}

function Session.Start(cell)
    assert(string.lower(cell) == string.lower(Session.StartingCell), 'No player start defined for ' .. cell)
    return 'oblivion.esm:0x7', 'CGPlayerStartMarker', {
        RequireExactContent = true,
        CheckpointOnShutdown = true,
        -- Admission grants refer to short-lived actors. Never transfer them to a new session.
        TransientAttributes = {'EscortActorId', 'TravelActorId'},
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

local function CameraPose(yaw, pitch, previewYaw)
    if previewYaw then
        -- Keep the off-center portrait facing the spawn direction, with the gate behind it.
        return character.EyeHeight, yaw + previewYaw, 0
    end

    return character.EyeHeight, yaw, pitch
end

function Session.Presentation()
    return presentation, CameraPose
end

local function Velocity(input, _seconds, _position, _actor, grounded, onSlope)
    local speed = if input.Sneak then 55 elseif input.Run then 220 else 110
    local scale = speed / math.max(1, math.sqrt(input.Right ^ 2 + input.Forward ^ 2))
    local jump = if input.Jump and grounded and not onSlope then 240 else 0

    return input.Right * scale, input.Forward * scale, jump, false, nil, nil
end

function Session.Movement()
    return character, Velocity
end

local prisonSwitch = 'oblivion.esm:0x4e90d'
local prisonWall = 'oblivion.esm:0x1fc41'
local tunnelDoor = 'oblivion.esm:0x248b2'

function Session.Mechanisms()
    return {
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

    if request.TargetType == 'Activator' then
        -- Only the escort operates this switch during character generation.
        -- No player or client script can grant the server's authorization.
        if reference == prisonSwitch and target:GetAttribute('EscortActorId') == request.ActorId then
            return 'Standard', 'Open'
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
        if reference ~= tunnelDoor or target:GetAttribute('TravelActorId') ~= request.ActorId then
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

    return function(delta)
        seconds += delta
        clock:SetAttribute('Seconds', seconds, true)
    end
end

return table.freeze(Session)
