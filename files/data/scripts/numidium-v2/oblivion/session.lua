-- Shared by world preparation, authoritative simulation and client prediction.
local Session = {
    StartingCell = 'ImperialDungeon01',
}

function Session.Start(cell)
    assert(string.lower(cell) == string.lower(Session.StartingCell), 'No player start defined for ' .. cell)
    return 'oblivion.esm:0x7', 'CGPlayerStartMarker'
end

-- Feet-relative dimensions in world units. Limit the floor search to the marker's
-- immediate vicinity so a missing floor cannot spawn the player on another level.
local character = table.freeze({
    Radius = 24,
    Height = 128,
    EyeHeight = 112,
    SpawnLift = 16,
    SpawnDrop = 48,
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

local function FirstPersonCamera(yaw, pitch)
    return character.EyeHeight, yaw, pitch
end

function Session.Presentation()
    return presentation, FirstPersonCamera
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

local function Reject()
    return 'Reject'
end

function Session.Activation()
    return Reject, 1
end

function Session.Simulation(clock)
    local seconds = clock:GetAttribute('Seconds') or 0

    return function(delta)
        seconds += delta
        clock:SetAttribute('Seconds', seconds, true)
    end
end

return table.freeze(Session)
